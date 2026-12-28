import Foundation
import SwiftUI
import AVFAudio
import Combine

final class BronzeLiveValue<Value: Equatable>: ObservableObject {
    @Published private(set) var value: Value
    init(_ value: Value) { self.value = value }
    func update(_ next: Value) {
        if next != value { value = next }
    }
}

/// Junta as mensagens MIDI que chegam antes de a tela processar a anterior.
/// Um controle que só muda de valor fica com o último; quem cruza o meio (64)
/// continua separado, para nenhum aperto de botão ou pedal se perder. Assim o
/// app nunca acumula fila e o controle na tela acompanha o controlador.
final class BronzeMIDIInbox: @unchecked Sendable {
    enum Event {
        case control(slot: Int, device: String, channel: Int, cc: Int, value: Int)
        case pitch(slot: Int, value: Int)

        func replaces(_ old: Event) -> Bool {
            switch (old, self) {
            case let (.pitch(a, _), .pitch(b, _)): return a == b
            case let (.control(s0, d0, ch0, cc0, v0), .control(s1, d1, ch1, cc1, v1)):
                return s0 == s1 && ch0 == ch1 && cc0 == cc1 && d0 == d1 && (v0 >= 64) == (v1 >= 64)
            default: return false
            }
        }
    }
    private let lock = NSLock()
    private var events: [Event] = []
    private var scheduled = false

    /// Devolve true quando quem chamou deve agendar a entrega na tela.
    func push(_ event: Event) -> Bool {
        lock.lock(); defer { lock.unlock() }
        if let last = events.lastIndex(where: { event.replaces($0) }) {
            events[last] = event
        } else {
            events.append(event)
        }
        if scheduled { return false }
        scheduled = true
        return true
    }

    func drain() -> [Event] {
        lock.lock(); defer { lock.unlock() }
        let batch = events
        events.removeAll(keepingCapacity: true)
        scheduled = false
        return batch
    }
}

/// Repassa as mudanças do model para a tela principal, menos enquanto um modal de tela cheia
/// (Settings, Organ, Drummer, playlist, biblioteca, Config) a cobre: escondida, ela não precisa
/// ser recalculada a cada passo de um knob. Ao fechar o modal, atualiza uma vez só.
@MainActor
final class BronzeCoverGate: ObservableObject {
    let objectWillChange = ObservableObjectPublisher()
    private var subscription: AnyCancellable?
    private var missed = false
    private(set) var covered = false
    init(_ source: ObservableObjectPublisher) {
        subscription = source.sink { [weak self] _ in
            guard let self else { return }
            if self.covered { self.missed = true } else { self.objectWillChange.send() }
        }
    }
    func setCovered(_ next: Bool) {
        guard next != covered else { return }
        covered = next
        if !next && missed { missed = false; objectWillChange.send() }
    }
}

/// Arraste em andamento num controle de ajuste (knobs do Settings, sliders, drawbars). Enquanto
/// durar, o model avisa a tela no máximo algumas vezes por segundo: o motor recebe todos os valores
/// na hora e o controle arrastado desenha a própria posição, então o dedo segue fluido mesmo no
/// iPad antigo, onde redesenhar o Settings inteiro a cada passo do arraste travava.
@MainActor
enum BronzeInteraction {
    private(set) static var active = false
    private static var depth = 0
    fileprivate static var onEnd: [() -> Void] = []
    /// Escrita do próprio controle arrastado: ele, o valor dele e as curvas se redesenham sozinhos,
    /// então a tela inteira só é avisada uma vez, ao soltar.
    private(set) static var writing = false
    static func write(_ change: () -> Void) {
        let outer = writing
        writing = active
        change()
        writing = outer
    }
    static func begin() { depth += 1; active = true }
    static func end() {
        guard depth > 0 else { return }
        depth -= 1
        guard depth == 0 else { return }
        active = false
        onEnd.forEach { $0() }
    }
}

/// O @Published do model, com uma diferença: durante um arraste (BronzeInteraction) o aviso à tela
/// sai no máximo algumas vezes por segundo. Fora disso funciona igual ao @Published.
@propertyWrapper
struct BronzeModelState<Value> {
    private var value: Value
    init(wrappedValue: Value) { value = wrappedValue }
    @available(*, unavailable, message: "@BronzeModelState só existe dentro do BronzeNativeAppModel")
    var wrappedValue: Value { get { fatalError() } set { fatalError() } }
    @MainActor static subscript(_enclosingInstance model: BronzeNativeAppModel,
                                wrapped wrappedKeyPath: ReferenceWritableKeyPath<BronzeNativeAppModel, Value>,
                                storage storageKeyPath: ReferenceWritableKeyPath<BronzeNativeAppModel, BronzeModelState<Value>>) -> Value {
        get { model[keyPath: storageKeyPath].value }
        set {
            model.stateWillChange()
            model[keyPath: storageKeyPath].value = newValue
        }
    }
}

@MainActor
final class BronzeNativeAppModel: ObservableObject {
    let objectWillChange = ObservableObjectPublisher()
    lazy var coverGate = BronzeCoverGate(objectWillChange)
    private var interactionPublishPending = false
    private var lastInteractionPublish: CFTimeInterval = 0
    private var observesInteractionEnd = false
    private static let interactionPublishInterval: CFTimeInterval = BronzePlayerLayout.runsOnMac ? 0.08 : 0.16
    /// Avisa a tela de uma mudança; durante um arraste, junta os avisos (o último valor sempre aparece).
    func stateWillChange() {
        guard BronzeInteraction.active else { objectWillChange.send(); return }
        if !observesInteractionEnd {
            observesInteractionEnd = true
            BronzeInteraction.onEnd.append { [weak self] in self?.finishInteraction() }
        }
        if BronzeInteraction.writing {
            writtenInInteraction = true
            tickDrag()
            return
        }
        let now = ProcessInfo.processInfo.systemUptime
        let wait = Self.interactionPublishInterval - (now - lastInteractionPublish)
        if wait <= 0 {
            lastInteractionPublish = now
            objectWillChange.send()
        } else if !interactionPublishPending {
            interactionPublishPending = true
            DispatchQueue.main.asyncAfter(deadline: .now() + wait) { [weak self] in self?.flushInteractionPublish() }
        }
    }
    /// Anda a cada valor do arraste (no máximo 30 vezes por segundo): curvas e textos ligados ao
    /// controle leem o model de novo por aqui, sem redesenhar a tela.
    let dragTick = BronzeLiveValue(0)
    private var writtenInInteraction = false
    private var dragTickPending = false
    private func tickDrag() {
        guard !dragTickPending else { return }
        dragTickPending = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.033) { [weak self] in
            guard let self else { return }
            self.dragTickPending = false
            self.dragTick.update(self.dragTick.value &+ 1)
        }
    }
    private func finishInteraction() {
        if writtenInInteraction { writtenInInteraction = false; interactionPublishPending = true }
        flushInteractionPublish()
    }
    private func flushInteractionPublish() {
        guard interactionPublishPending else { return }
        interactionPublishPending = false
        lastInteractionPublish = ProcessInfo.processInfo.systemUptime
        objectWillChange.send()
    }
    /// Tela principal coberta: os medidores dela (escondidos) param de animar.
    private var mainScreenCovered = false
    func setMainScreenCovered(_ covered: Bool) {
        mainScreenCovered = covered
        coverGate.setCovered(covered)
    }
    enum EnvelopeParameter: String, CaseIterable, Identifiable {
        case attack = "Attack"
        case release = "Release"
        case hold = "Hold"
        case decay = "Decay"
        case sustain = "Sustain"

        var id: String { rawValue }
    }

    typealias ModuleEnvelope = BronzeEnvelope

    enum EngineState: Equatable {
        case idle
        case starting
        case ready
        case failed(String)
    }

    struct MidiDevice: Identifiable, Hashable {
        let id: String
        let name: String
    }

    struct UserSoundFont: Identifiable, Hashable, Sendable {
        let url: URL
        let id: String
        let name: String
        let byteSize: Int

        init(url: URL, byteSize: Int? = nil) {
            let canonical = url.resolvingSymlinksInPath().standardizedFileURL
            self.url = canonical
            id = BronzeSessionStore.soundFontIdentity(canonical)
            name = canonical.deletingPathExtension().lastPathComponent
            self.byteSize = byteSize ?? (try? canonical.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
        }
    }

    struct BundledLoop: Identifiable, Sendable {
        let id: Int
        let name: String
        let fileName: String
        let numerator: Int
        let denominator: Int
        var isLoop = true
        var mediaKey: String?
        var playlistID: UUID?
        var trackID: UUID?
    }

    let bundledLoops: [BundledLoop] = BronzePlayerLayout.mobile ? [] : [
        BundledLoop(id: 1, name: "Beat 4/4", fileName: "Beat 4-4", numerator: 4, denominator: 4),
        BundledLoop(id: 2, name: "Beat 4/4 - 2", fileName: "Beat 4-4 2", numerator: 4, denominator: 4),
        BundledLoop(id: 3, name: "Beat 6/8", fileName: "Beat 6-8", numerator: 6, denominator: 8)
    ]
    @BronzeModelState private(set) var selectedLoop: BundledLoop? { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var loadingLoop = false
    @BronzeModelState private(set) var loopPlaying = false
    let trackClock = BronzeLiveValue(0.0)
    // Display de acordes do transporte: o último acorde tocado no MIDI 1.
    let chordDisplay = BronzeLiveValue("")
    private var chordNotes: [Int: Int] = [:]
    private var chordSustained = Set<Int>()
    private var chordPedal = false
    private(set) var loopPosition: Double {
        get { trackClock.value }
        set { trackClock.update(newValue) }
    }
    @BronzeModelState private(set) var loopDuration = 0.0
    private var loopDurations: [Int: Double] = [:]
    private var trackStatusPending = false

    let engine: HookKeysNativeEngine
    /// Tempo da DAW quando o Bronze Keys roda como Audio Unit.
    private var hostTempo: Double?
    @BronzeModelState private(set) var engineState: EngineState = .idle
    @BronzeModelState private(set) var midiDevices: [MidiDevice] = []
    @BronzeModelState var selectedModule = 0 { didSet { scheduleSessionSave() } }
    @BronzeModelState var page: Page = .modules
    @BronzeModelState var tempo = 120.0 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var metronomeEnabled = false
    @BronzeModelState private(set) var loopClickEnabled = true { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var metronomeClickSound = 1 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var metronomeAccent = false { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var metronomeDoubleTime = false { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var timeSignatureNumerator = 4 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var timeSignatureDenominator = 4 { didSet { scheduleSessionSave() } }
    let moduleLevels = (0..<BronzePlayerLayout.moduleCount).map { _ in BronzeLiveValue(SIMD2<Double>.zero) }
    let outputLevels = (0..<5).map { _ in BronzeLiveValue(0.0) }
    @BronzeModelState private(set) var catalogDownloadTotal = 0
    @BronzeModelState private(set) var catalogDownloadCompleted = 0
    @BronzeModelState private(set) var catalogDownloadName: String?
    @BronzeModelState private(set) var catalogDownloadID: String?
    /// O progresso do download fica fora do model: atualiza até 10 vezes por segundo e,
    /// publicado aqui, redesenhava o app inteiro durante o download.
    let catalogDownloadLive = BronzeLiveValue(BronzeDownloadProgress())
    /// Só a porcentagem inteira, para a grade da biblioteca e o transporte redesenharem quando ela muda.
    let catalogDownloadPercent = BronzeLiveValue<Int?>(nil)
    var catalogDownloadProgress: BronzeDownloadProgress { catalogDownloadLive.value }
    private func setCatalogDownloadProgress(_ next: BronzeDownloadProgress) {
        catalogDownloadLive.update(next)
        catalogDownloadPercent.update(next.fraction.map { Int($0 * 100) })
    }
    @BronzeModelState private(set) var catalogDownloadInstalling = false
    @BronzeModelState private(set) var catalogDownloadError: String?
    var catalogDownloadOverall: Double {
        min(1, (Double(catalogDownloadCompleted) + (catalogDownloadProgress.fraction ?? 0)) / Double(max(1, catalogDownloadTotal)))
    }
    private var catalogDownloadTask: Task<Void, Never>?
    @BronzeModelState private(set) var catalogDownloadQueue: [BronzeCatalogSound] = []

    func catalogDownloadQueued(_ id: String) -> Bool {
        catalogDownloadID == id || catalogDownloadQueue.contains { $0.id == id }
    }
    @BronzeModelState private(set) var memoryMB = 0
    /// CPU e RAM ficam fora do model: publicados aqui, redesenhavam o app inteiro a cada 2 s.
    let memoryLive = BronzeLiveValue<Int?>(nil)
    var memoryPercent: Int? { memoryLive.value }
    #if targetEnvironment(macCatalyst)
    let cpuLive = BronzeLiveValue<Int?>(nil)
    var cpuPercent: Int? { cpuLive.value }
    private var previousCPUSample: (wall: Double, cpu: Double)?

    private func refreshCPUUsage() {
        var usage = rusage()
        guard getrusage(RUSAGE_SELF, &usage) == 0 else { return }
        let cpu = Double(usage.ru_utime.tv_sec) + Double(usage.ru_utime.tv_usec) / 1_000_000
            + Double(usage.ru_stime.tv_sec) + Double(usage.ru_stime.tv_usec) / 1_000_000
        let now = ProcessInfo.processInfo.systemUptime
        defer { previousCPUSample = (now, cpu) }
        guard let previous = previousCPUSample, now > previous.wall else { return }
        // Same scale as Windows: this process divided by total logical CPU capacity.
        let capacity = Double(max(1, ProcessInfo.processInfo.activeProcessorCount))
        let percent = min(100, max(0, Int((100 * (cpu - previous.cpu) / (now - previous.wall) / capacity).rounded())))
        cpuLive.update(percent)
    }
    #endif
    private var meterFrame = 0
    private var lastMeterTime = ProcessInfo.processInfo.systemUptime
    var compressorMeterModule: Int?
    let compressorLevels = (0..<2).map { _ in BronzeLiveValue(0.0) }
    /// Medidores do mixer do Bronze Drummer aberto: canais 0-12 e o Master (13).
    let drummerLevels = (0...BronzeDrummerKit.masterIndex).map { _ in BronzeLiveValue(SIMD2<Double>.zero) }
    var drummerMeterModule: Int?
    /// Compressor de um canal do Drummer aberto (0-12, Master 13): o medidor lê o compressor dele, não o do módulo.
    var drummerCompressorChannel: Int?
    // Os faders não redesenham a tela inteira: cada fader lê o seu liveFaders.
    // Mover pelo dedo ou pelo MIDI fica leve; trocar de preset ainda avisa a tela.
    var moduleFaders = Array(repeating: 1.0, count: BronzePlayerLayout.moduleCount) {
        willSet { if !quietUpdate { stateWillChange() } }
        didSet {
            for (live, value) in zip(liveFaders, moduleFaders) { live.update(value) }
            scheduleSessionSave()
        }
    }
    let liveFaders = (0..<BronzePlayerLayout.moduleCount).map { _ in BronzeLiveValue(1.0) }
    // O mesmo para os volumes do topo e para o filtro dos pads: cada knob lê só o valor dele.
    let liveMixerLevels = BronzeMixerSettings().levels.map { BronzeLiveValue($0) }
    let livePadFilter = BronzeLiveValue(SIMD2(0.0, 1.0))
    private var quietUpdate = false
    private let midiInbox = BronzeMIDIInbox()
    @BronzeModelState private(set) var moduleEnabled = (0..<BronzePlayerLayout.moduleCount).map { $0 == 6 } { didSet { scheduleSessionSave(); refreshDrummerRealtime() } }
    @BronzeModelState private(set) var soloModule: Int? { didSet { scheduleSessionSave(); refreshDrummerRealtime() } }
    @BronzeModelState var controlError: String?
    @BronzeModelState private(set) var userSoundFonts: [UserSoundFont] = [] { didSet { indexSoundFonts() } }
    private var soundFontsByKey: [String: UserSoundFont] = [:]
    private var catalogIDsByFontKey: [String: String] = [:]
    private(set) var userOnlySoundFonts: [UserSoundFont] = []
    // Arquivo antigo -> novo de timbres da biblioteca atualizados, trocados
    // quando a fila de downloads termina.
    private var pendingLibraryReplacements: [String: String] = [:]
    private(set) var userOnlySoundFontBytes = 0
    @BronzeModelState private(set) var downloadedSoundID: String?
    @BronzeModelState private(set) var loadingSoundFontModule: Int?
    @BronzeModelState private(set) var moduleSoundFonts: [UserSoundFont?] = Array(repeating: nil, count: BronzePlayerLayout.moduleCount) {
        didSet {
            scheduleSessionSave()
            // Um SF2 no módulo tira o Bronze Drummer dele.
            for index in drummerKits.keys where moduleSoundFonts.indices.contains(index) && moduleSoundFonts[index] != nil {
                drummerKits[index] = nil
            }
            // O Vocoder em cima de um timbre da biblioteca depende de ele estar no módulo.
            syncVocoderEngine()
        }
    }
    /// Módulos com o Vocoder: a voz da entrada molda o som tocado no teclado.
    @BronzeModelState var moduleVocoders: [BronzeVocoder?] = Array(repeating: nil, count: BronzePlayerLayout.moduleCount) {
        didSet { scheduleSessionSave(); syncVocoderEngine() }
    }
    /// O que já foi mandado ao motor de cada Vocoder.
    var sentVocoders: [BronzeVocoder?] = Array(repeating: nil, count: BronzePlayerLayout.moduleCount)
    @BronzeModelState var voiceInputDenied = false
    var voiceInputOpen = false
    var voiceIsolationOn = false
    /// Preset ou timbre entrando: o motor recebe o Vocoder uma vez só, no fim.
    var adoptingVocoders = false
    var voiceInputAsking = false
    var voiceInputTimer: Timer?
    var vocoderMeterModule: Int?
    let vocoderLevels = BronzeLiveValue(BronzeVocoderLevels())
    /// Módulos com o Bronze Drummer (iPad e Mac). Por enquanto só a interface: o som das peças vem depois.
    @BronzeModelState var drummerKits: [Int: BronzeDrummerKit] = BronzeDrummerKit.loadSaved() {
        didSet { scheduleDrummerSave(); syncDrummerEngine() }
    }
    /// O que já foi mandado ao motor de cada Bronze Drummer (peças, mix, envelope e efeitos).
    let drummerEngine = BronzeDrummerEngineCache()
    /// Caminho rápido do MIDI do Bronze Drummer (toca na thread do MIDI, sem esperar a tela).
    let drummerRealtime = BronzeDrummerRealtime()
    /// Última batida do Bronze Drummer: a tela Kit acende a peça em amarelo.
    /// Fica fora dos @BronzeModelState do modelo: uma batida não redesenha o app inteiro, só o brilho.
    let drummerHits = BronzeDrummerHitCenter()
    /// Pacote adicional do Bronze Drummer (SF2 e WAV baixados do R2 quando ele é selecionado pela primeira vez).
    let drummerPack = BronzeDrummerPack()
    let drummerCapture = BronzeDrummerMIDICapture()
    let drummerPedal = BronzeDrummerPedalState()
    /// Última versão salva (Save) de cada kit: o que difere dela aparece com * em amarelo.
    @BronzeModelState var drummerSavedKits: [Int: BronzeDrummerKit] = BronzeDrummerKit.loadSaved(saved: true) { didSet { BronzeDrummerKit.save(drummerSavedKits, saved: true) } }
    @BronzeModelState private(set) var moduleEnvelopes = (0..<BronzePlayerLayout.moduleCount).map { $0 == 7 ? BronzeSynth().envelope : $0 == 6 ? .organ : ModuleEnvelope() } { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var moduleEqualizers = Array(repeating: BronzeEqualizer(), count: BronzePlayerLayout.moduleCount) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var moduleReverbs = Array(repeating: BronzeReverb(), count: BronzePlayerLayout.moduleCount)
    @BronzeModelState private(set) var updatingReverb = false
    private var committedReverbs = Array(repeating: BronzeReverb(), count: BronzePlayerLayout.moduleCount)
    private var pendingReverbs: [Int: BronzeReverb] = [:]
    @BronzeModelState private(set) var moduleDelays = Array(repeating: BronzeDelay(), count: BronzePlayerLayout.moduleCount)
    @BronzeModelState private(set) var updatingDelay = false
    private var committedDelays = Array(repeating: BronzeDelay(), count: BronzePlayerLayout.moduleCount)
    private var pendingDelays: [Int: BronzeDelay] = [:]
    @BronzeModelState private(set) var moduleSoundEffects = Array(repeating: BronzeSoundEffects(), count: BronzePlayerLayout.moduleCount)
    @BronzeModelState private(set) var synth = BronzeSynth()
    @BronzeModelState private(set) var modulePulses = Array(repeating: BronzePulse(), count: BronzePlayerLayout.moduleCount) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var moduleArpeggiators = Array(repeating: BronzeArpeggiator(), count: BronzePlayerLayout.moduleCount) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var modulePerformance = (0..<BronzePlayerLayout.moduleCount).map({ BronzeModulePerformance.initial($0) }) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var moduleTones = Array(repeating: BronzeTone(), count: BronzePlayerLayout.moduleCount) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var updatingSoundEffects = false
    private var committedSoundEffects = Array(repeating: BronzeSoundEffects(), count: BronzePlayerLayout.moduleCount)
    private var pendingSoundEffects: [Int: BronzeSoundEffects] = [:]
    var updatingEffects: Bool { updatingReverb || updatingDelay || updatingSoundEffects }
    // Quem mostra o filtro dos pads lê o livePadFilter (a tela inteira não é avisada).
    private(set) var padFilterLow = 0.0 { didSet { livePadFilter.update(SIMD2(padFilterLow, padFilterHigh)); scheduleSessionSave() } }
    private(set) var padFilterHigh = 1.0 { didSet { livePadFilter.update(SIMD2(padFilterLow, padFilterHigh)); scheduleSessionSave() } }
    @BronzeModelState private(set) var selectedPadBank = 0 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var liteMode = UserDefaults.standard.bool(forKey: "bronze.liteMode")
    private var activePadBank = 0
    private var pressedEffects = Set<Int>()
    @BronzeModelState var activePad: Int?
    @BronzeModelState var activeEffect: Int?
    @BronzeModelState var organDrawbars = [1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0] { didSet { scheduleSessionSave() } }
    /// Bronze B3 de dois manuais: drawbars do Lower (vêm todos fechados) e o dispositivo de cada manual
    /// (Map Keyboard): -2 = o do módulo (padrão), -1 = todos os dispositivos ativos, 0..2 = MIDI 1 a 3.
    @BronzeModelState var organLowerDrawbars = Array(repeating: 0.0, count: 9) { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var organUpperInput = -2 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var organLowerInput = -2 { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var organRotary = BronzeOrganRotary() { didSet { scheduleSessionSave() } }
    var organRotaryFast: Bool { organRotary.speed == 2 }
    @BronzeModelState private(set) var organCabinetEnabled = true { didSet { scheduleSessionSave() } }
    @BronzeModelState private(set) var bundledEffectsReady = false
    private(set) var workspace = BronzeUserWorkspace() {
        willSet { if !quietUpdate { stateWillChange() } }
        didSet {
            if oldValue.catalogDownloads != workspace.catalogDownloads { indexSoundFonts() }
            if oldValue.midi != workspace.midi { syncBlockedNotes() }
            if oldValue.globalVelocity != workspace.globalVelocity { BronzeGlobalVelocity.shared.value = globalVelocity }
            for (live, value) in zip(liveMixerLevels, mixer.levels) { live.update(value) }
            scheduleSessionSave()
        }
    }
    @BronzeModelState private(set) var importingMedia = false
    @BronzeModelState private(set) var loadingFXBank = false
    let effectLevels = (0..<12).map { _ in BronzeLiveValue(0.0) }
    // Luz do botão do efeito enquanto o dedo/clique está nele (o nível acima
    // mantém a luz acesa enquanto o som toca).
    let effectPressed = (0..<12).map { _ in BronzeLiveValue(false) }
    // Lateral de Pads + FX aberta: os níveis dos efeitos também são lidos fora da página Pads.
    var effectMetersInSidebar = false
    private var readyFX = Set<Int>()
    private var heldKeyboardNotes = Set<Int>()
    private var keyboardNoteRoutes: [Int: Int] = [:]
    private var keyboardPitchRoute: Int?
    private var keyboardModulationRoute: Int?
    private var midiKeyboard = BronzeMIDIKeyboardState()
    let midiKeyboardNotes = BronzeLiveValue(Set<Int>())
    @BronzeModelState private(set) var presets = BronzeNativeSession().presets
    @BronzeModelState private(set) var presetBank = 0
    @BronzeModelState private(set) var activePreset: Int?
    private let presetWarmQueue = DispatchQueue(label: "bronze.preset.warm", qos: .utility)
    @BronzeModelState private(set) var isApplyingSnapshot = false
    @BronzeModelState private(set) var persistenceAvailable = false
    struct BackupExport: Identifiable { let url: URL; var id: String { url.path } }
    @BronzeModelState var backupExport: BackupExport?
    @BronzeModelState private(set) var backupBusy = false
    @BronzeModelState var backupMessage = ""
    // Export preset / Exportar banco and their imports.
    enum PresetTransferTarget: Equatable { case preset(Int), bank(Int) }
    @BronzeModelState var presetTransferExport: BackupExport?
    @BronzeModelState private(set) var presetTransferBusy = false
    @BronzeModelState var presetTransferMessage = ""
    @BronzeModelState var learningTarget: String? { didSet { if oldValue != learningTarget { syncBlockedNotes() } } }
    @BronzeModelState var rangeLearnModule: Int?
    @BronzeModelState var rangeLearnLow = true
    private var tempoTaps: [TimeInterval] = []
    var mixer: BronzeMixerSettings { workspace.mixer ?? BronzeMixerSettings() }

    func setMixerLevel(_ index: Int, value: Double) {
        guard (0..<5).contains(index), value.isFinite, !isApplyingSnapshot else { return }
        var next = mixer; next.levels[index] = min(1, max(0, value))
        quietUpdate = true
        workspace.mixer = next
        quietUpdate = false
        applyMixer()
    }

    func toggleMixerOutput(_ index: Int) {
        guard (0..<5).contains(index), !isApplyingSnapshot else { return }
        var next = mixer; next.enabled[index].toggle(); workspace.mixer = next; applyMixer()
    }

    func shiftGlobalPitch(octave: Int = 0, transpose: Int = 0) {
        guard !isApplyingSnapshot else { return }
        var next = mixer
        next.octave = min(3, max(-3, next.octave + octave))
        next.transpose = min(12, max(-12, next.transpose + transpose))
        guard engine.setGlobalTranspose(next.octave * 12 + next.transpose) else { return }
        workspace.mixer = next
    }

    func toggleGlobalMono() {
        guard !isApplyingSnapshot else { return }
        var next = mixer; next.mono.toggle()
        for index in BronzePlayerLayout.moduleIDs {
            var config = modulePerformance[index]; config.dualMono = next.mono
            setPerformance(config, moduleIndex: index)
        }
        workspace.mixer = next
    }

    func tapTempo() {
        let now = ProcessInfo.processInfo.systemUptime
        if let previous = tempoTaps.last, now - previous > 2 { tempoTaps.removeAll() }
        tempoTaps.append(now); tempoTaps = Array(tempoTaps.suffix(5))
        if tempoTaps.count > 1 { setTempo(60 * Double(tempoTaps.count - 1) / (now - tempoTaps[0])) }
    }

    func learnRange(module: Int, low: Bool) {
        guard moduleIsAvailable(module) else { return }
        if rangeLearnModule == module && rangeLearnLow == low { rangeLearnModule = nil }
        else { rangeLearnModule = module; rangeLearnLow = low }
    }

    // Key Range de fábrica: as 88 teclas, A-1 (MIDI 21) a C7 (MIDI 108).
    static let defaultRange = 21...108

    func resetRange(module: Int) {
        guard moduleIsAvailable(module), (0..<BronzePlayerLayout.moduleCount).contains(module) else { return }
        if rangeLearnModule == module { rangeLearnModule = nil }
        var config = modulePerformance[module]
        config.lowNote = Self.defaultRange.lowerBound; config.highNote = Self.defaultRange.upperBound
        setPerformance(config, moduleIndex: module)
    }

    private func acceptRangeNote(_ note: Int) {
        guard let index = rangeLearnModule, (0..<BronzePlayerLayout.moduleCount).contains(index), (0...127).contains(note) else { return }
        var config = modulePerformance[index]
        if rangeLearnLow { config.lowNote = note; config.highNote = max(note, config.highNote) }
        else { config.highNote = note; config.lowNote = min(note, config.lowNote) }
        setPerformance(config, moduleIndex: index); rangeLearnModule = nil
    }

    func copyPreset(at index: Int) -> BronzePresetSlot? {
        guard BronzePlayerLayout.containsPreset(index), !isApplyingSnapshot else { return nil }
        if index == activePreset { storeActivePreset() }
        return presets[index].modules == nil ? nil : presets[index]
    }

    func copyBank(_ bank: Int) -> BronzeBankClipboard? {
        guard (0..<BronzePlayerLayout.bankCount).contains(bank), !isApplyingSnapshot else { return nil }
        storeActivePreset()
        let start = bank * 16
        return BronzeBankClipboard(source: bank, name: presetBankName(bank), faders: bankFaders(bank),
            slots: Array(presets[start..<(start + BronzePlayerLayout.slotsPerBank)]))
    }

    func pasteBank(_ copy: BronzeBankClipboard, at bank: Int) {
        guard copy.source != bank, (0..<BronzePlayerLayout.bankCount).contains(bank),
              copy.slots.count == BronzePlayerLayout.slotsPerBank, persistenceAvailable,
              !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil else { return }
        let start = bank * 16
        let commit = { [self] in
            presets.replaceSubrange(start..<(start + copy.slots.count), with: copy.slots)
            workspace.bankFaders = (workspace.bankFaders ?? [:]).merging([bank: copy.faders]) { _, new in new }
            let defaultNames = ["A", "B", "C", "D", "E", "F"]
            renamePresetBank(bank, name: copy.name == defaultNames[copy.source] ? defaultNames[bank] : copy.name)
        }
        if let active = activePreset, active / 16 == bank {
            recallPreset(active, replacement: copy.slots[active % 16], faders: copy.faders, onApplied: commit)
        } else {
            commit()
            preparePresetSounds()
            saveSessionNow()
        }
    }

    var moduleFavorites: [BronzeModuleFavorite] { workspace.moduleFavorites ?? [] }

    /// Favorites are numbered in the order they were saved: "001 - Timbre".
    static func favoriteLabel(_ position: Int, name: String) -> String {
        String(format: "%03d", position + 1) + " - " + name
    }

    func favoriteLabel(_ favorite: BronzeModuleFavorite) -> String {
        Self.favoriteLabel(moduleFavorites.firstIndex { $0.id == favorite.id } ?? moduleFavorites.count, name: favorite.name)
    }

    /// Favorites split by the category of their timbre, in the order they were saved.
    var favoriteSections: [BronzeLibraryFolder.FavoriteSection<BronzeModuleFavorite>] {
        BronzeLibraryFolder.favorites(moduleFavorites, categories: account.categories) { favoriteSound($0) }
    }

    /// Selo do favorito: a pasta de onde o timbre vem, ou User para um SF2 próprio.
    func favoriteOrigin(_ favorite: BronzeModuleFavorite) -> String {
        if favorite.module.soundFontKey == nil && favorite.module.vocoder != nil { return BronzeVocoder.displayName }
        guard let sound = favoriteSound(favorite) else { return "User" }
        return BronzeLibraryFolder.folderName(of: sound, in: account.categories) ?? "User"
    }

    private func favoriteSound(_ favorite: BronzeModuleFavorite) -> BronzeCatalogSound? {
        guard let key = favorite.module.soundFontKey else { return nil }
        if let id = catalogIDsByFontKey[key] { return account.sound(withID: id) }
        // A library timbre that was deleted from the device is still found by its name.
        guard soundFontsByKey[key] == nil else { return nil }
        return account.categories.lazy.flatMap(\.sounds).first { $0.name == favorite.name }
    }

    /// Saves the module's timbre and all of its settings in Favorites. Only the
    /// SF2 modules (1 to 6) can be saved, and only with a timbre loaded.
    @discardableResult
    func saveModuleFavorite(_ moduleIndex: Int, name customName: String? = nil) -> Bool {
        guard BronzePlayerLayout.isNormal(moduleIndex), persistenceAvailable,
              !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil else { return false }
        let module = moduleSnapshot()[moduleIndex]
        guard module.soundFontKey != nil || module.vocoder != nil else {
            controlError = "Escolha um timbre neste módulo antes de salvar um favorito."
            return false
        }
        // O nome digitado no diálogo; vazio volta para o nome original do timbre.
        let typed = customName?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        let name = String(BronzeUserWorkspace.name(typed.isEmpty ? moduleSoundFonts[moduleIndex]?.name ?? (module.vocoder != nil ? BronzeVocoder.displayName : "") : typed,
                                                   fallback: "Favorito").prefix(40))
        let favorite = BronzeModuleFavorite(name: name, module: module)
        workspace.moduleFavorites = moduleFavorites + [favorite]
        saveSessionNow()
        return true
    }

    func removeModuleFavorite(_ id: UUID) {
        guard moduleFavorites.contains(where: { $0.id == id }) else { return }
        workspace.moduleFavorites = moduleFavorites.filter { $0.id != id }
        saveSessionNow()
    }

    var presetFavorites: [BronzePresetFavorite] { workspace.presetFavorites ?? [] }

    func presetFavoriteLabel(_ favorite: BronzePresetFavorite) -> String {
        Self.favoriteLabel(presetFavorites.firstIndex { $0.id == favorite.id } ?? presetFavorites.count, name: favorite.name)
    }

    /// Salva o preset inteiro (todos os módulos) em Favorites, na categoria Presets.
    @discardableResult
    func savePresetFavorite(_ index: Int) -> Bool {
        guard presets.indices.contains(index), persistenceAvailable, !isApplyingSnapshot, !updatingEffects,
              loadingSoundFontModule == nil else { return false }
        storeActivePreset()
        let slot = presets[index]
        guard slot.modules?.isEmpty == false else {
            presetTransferMessage = "Este preset está vazio: salve algo nele antes de colocar em Favorites."
            return false
        }
        guard presetFavorites.count < 512 else {
            presetTransferMessage = "Favorites aceita até 512 presets. Apague algum para salvar outro."
            return false
        }
        let name = String(BronzeUserWorkspace.name(slot.name == "Empty" ? "" : slot.name, fallback: "Preset").prefix(40))
        let favorite = BronzePresetFavorite(name: name, preset: slot)
        workspace.presetFavorites = presetFavorites + [favorite]
        saveSessionNow()
        presetTransferMessage = "\(presetFavoriteLabel(favorite)) salvo em Favorites › Presets."
        return true
    }

    func removePresetFavorite(_ id: UUID) {
        guard presetFavorites.contains(where: { $0.id == id }) else { return }
        workspace.presetFavorites = presetFavorites.filter { $0.id != id }
        saveSessionNow()
    }

    /// Carrega o preset favorito no preset que está tocando agora (nome, cor e todos os módulos).
    func applyPresetFavorite(_ favorite: BronzePresetFavorite) {
        guard persistenceAvailable, !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil, engineState == .ready else {
            controlError = "Aguarde o motor ficar pronto para aplicar o favorito."
            return
        }
        storeActivePreset()
        guard let active = activePreset else {
            controlError = "Escolha um preset antes de aplicar um preset favorito."
            return
        }
        var slot = favorite.preset
        slot.faderMappings = presets[active].faderMappings
        pastePreset(slot, at: active)
    }

    /// Loads a favorite into the module: its timbre and settings replace the
    /// module's. The module keeps its ON/OFF state and its fader.
    func applyModuleFavorite(_ favorite: BronzeModuleFavorite, moduleIndex: Int) {
        guard BronzePlayerLayout.isNormal(moduleIndex), persistenceAvailable,
              !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil, engineState == .ready else {
            controlError = "Aguarde o motor ficar pronto para aplicar o favorito."
            return
        }
        storeActivePreset()
        guard let active = activePreset else {
            controlError = "Não há preset livre neste banco para aplicar o favorito."
            return
        }
        var slot = presets[active]
        var modules = slot.modules ?? moduleSnapshot()
        var module = favorite.module
        module.enabled = modules[moduleIndex].enabled
        module.fader = modules[moduleIndex].fader
        modules[moduleIndex] = module
        slot.modules = modules
        recallPreset(active, replacement: slot)
    }

    func pastePreset(_ preset: BronzePresetSlot, at index: Int, onApplied: (() -> Void)? = nil) {
        guard BronzePlayerLayout.containsPreset(index), presets.indices.contains(index), preset.modules != nil, persistenceAvailable,
              !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil else { return }
        recallPreset(index, replacement: preset, onApplied: onApplied)
    }

    private func outputDb(_ index: Int) -> Float {
        mixer.levels[index] <= 0 ? -90 : Float(-90 + mixer.levels[index] * 90)
    }

    func setMixerRoute(_ index: Int, start: Int, count: Int) {
        guard (0..<5).contains(index) else { return }
        var next = mixer
        if next.channelStarts == nil { next.channelStarts = Array(repeating: 0, count: 5) }
        if next.channelCounts == nil { next.channelCounts = Array(repeating: 2, count: 5) }
        next.channelStarts?[index] = start; next.channelCounts?[index] = count
        guard (try? next.validate()) != nil else { return }
        workspace.mixer = next
        if index == 0 {
            _ = engine.configureTrackOutputChannelStart(start, channelCount: count, gainDb: outputDb(0), enabled: mixer.enabled[0])
            return
        }
        applyMixer()
        if index == 4 {
            for module in modulePerformance.indices where modulePerformance[module].usesDefaultOutput {
                var config = modulePerformance[module]; config.outputUsesDefault = true
                config.outputStart = start; config.outputCount = count
                setPerformance(config, moduleIndex: module)
            }
            // Presets that follow the shared output must not restore an old route.
            for preset in presets.indices {
                guard var modules = presets[preset].modules else { continue }
                for module in modules.indices {
                    var config = modules[module].performance ?? BronzeModulePerformance.initial(module)
                    if config.usesDefaultOutput {
                        config.outputUsesDefault = true; config.outputStart = start; config.outputCount = count
                        modules[module].performance = config
                    }
                }
                presets[preset].modules = modules
            }
        }
    }

    func panic() {
        stopPerformanceNotes(); endEffectTouches(); engine.stopAllNotes(); activePad = nil
        midiKeyboard.clear(); publishMIDIKeyboard()
        chordNotes.removeAll(); chordSustained.removeAll(); chordDisplay.update("")
    }

    // Só o dispositivo MIDI 1 (slot 0). Soltar as teclas mantém o último acorde.
    private func receiveChordNote(slot: Int, note: Int, velocity: Int) {
        guard slot == 0, (0...127).contains(note) else { return }
        if velocity > 0 { chordNotes[note, default: 0] += 1; chordSustained.remove(note) }
        else if let count = chordNotes[note] {
            chordNotes[note] = count > 1 ? count - 1 : nil
            // Com o sustain pisado a nota solta continua soando e no acorde.
            if count == 1 && chordPedal { chordSustained.insert(note) }
        }
        updateChordDisplay()
    }

    private func receiveChordPedal(slot: Int, value: Int) {
        guard slot == 0 else { return }
        chordPedal = value >= 64
        if !chordPedal { chordSustained.removeAll() }
        updateChordDisplay()
    }

    // Sem nada tocando (nem preso pelo sustain) o display volta para "–".
    private func updateChordDisplay() {
        let sounding = Set(chordNotes.keys).union(chordSustained)
        chordDisplay.update(sounding.isEmpty ? "" : BronzeChordName.name(Array(sounding)))
    }

    private func applyMixer() {
        applyLoopChannelMode()
        _ = engine.configureTrackOutputChannelStart(mixer.channelStart(0), channelCount: mixer.channelCount(0), gainDb: outputDb(0), enabled: mixer.enabled[0])
        _ = engine.setPadOutputGainDb(outputDb(1), enabled: mixer.enabled[1], channelStart: mixer.channelStart(1), channelCount: mixer.channelCount(1),
            lowCutHz: Float(20 * pow(1000, padFilterLow)), highCutHz: Float(20 * pow(1000, padFilterHigh)))
        _ = engine.setEffectOutputGainDb(outputDb(2), enabled: mixer.enabled[2], channelStart: mixer.channelStart(2), channelCount: mixer.channelCount(2))
        _ = engine.setOutputGainDb(outputDb(4), enabled: mixer.enabled[4], channelStart: mixer.channelStart(4), channelCount: mixer.channelCount(4))
        _ = engine.setGlobalTranspose(mixer.octave * 12 + mixer.transpose)
        _ = engine.setMetronomeOutputChannelStart(mixer.channelStart(3), channelCount: mixer.channelCount(3))
        engine.setSeamlessPresetSwitching(UserDefaults.standard.bool(forKey: "bronze.seamless"))
        applyMetronome(restart: false)
    }
    @BronzeModelState var midiLearnMessage = ""
    private var mx61Banks: [String: MX61PerformanceBank] = [:]
    private var presetRecallInProgress = false
    private var queuedMIDIPreset: Int?
    private var ccPrevious: [String: (Int, Double)] = [:]
    private var pendingSessionSave: DispatchWorkItem?
    private let persistenceQueue = DispatchQueue(label: "app.bronzekeys.native.session", qos: .utility)

    enum Page: String, CaseIterable, Identifiable {
        case modules = "Módulos"
        case organ = "Bronze B3"
        case pads = "Pads / FX"
        case presets = "Presets"
        case loops = "Loops"
        var id: String { rawValue }
    }

    private var meterTimer: Timer?
    private var lifecycleObserver: NSObjectProtocol?
    private var disconnectObserver: NSObjectProtocol?
    #if !targetEnvironment(macCatalyst)
    private var routeObserver: NSObjectProtocol?
    private var interruptionObserver: NSObjectProtocol?
    private var foregroundObserver: NSObjectProtocol?
    private var engineConfigurationObserver: NSObjectProtocol?
    private var audioInterrupted = false
    private var routeRefresh: Task<Void, Never>?
    #endif
    #if targetEnvironment(macCatalyst)
    private var audioWatchdog: Timer?
    private var audioWatchdogBusy = false
    #endif
    let audioQueue = DispatchQueue(
        label: "app.bronzekeys.native.audio-start",
        qos: .userInitiated
    )

    let account: BronzeNativeAccount
    private var catalogObserver: AnyCancellable?
    private var libraryAccessObserver: AnyCancellable?

    /// Library sounds already downloaded that this device may not play now (the library
    /// was blocked). They stay in the presets and on disk but are not loaded in the engine.
    private final class LockedSoundFonts: @unchecked Sendable {
        private let lock = NSLock()
        private var keys = Set<String>()
        func contains(_ key: String) -> Bool { lock.lock(); defer { lock.unlock() }; return keys.contains(key) }
        func replace(_ value: Set<String>) -> Bool {
            lock.lock(); defer { lock.unlock() }
            guard keys != value else { return false }
            keys = value
            return true
        }
    }
    nonisolated private static let lockedSoundFonts = LockedSoundFonts()

    init(account: BronzeNativeAccount, engine: HookKeysNativeEngine = HookKeysNativeEngine()) {
        self.account = account
        self.engine = engine
        engine.setLiteMode(liteMode)
        engine.onHostTempo = { [weak self] bpm in
            guard let self else { return }
            self.hostTempo = bpm
            if self.engineState == .ready { self.setTempo(bpm) }
        }
        // O catálogo pode chegar depois da sessão: só então se sabe quais
        // módulos têm piano e podem tocar o Pedal Noise.
        catalogObserver = account.$categories.dropFirst().receive(on: DispatchQueue.main).sink { [weak self] _ in
            self?.resendPedalNoise()
            self?.refreshLockedSoundFonts()
        }
        // Blocked or unlocked again: lock or reload the paid sounds already downloaded.
        libraryAccessObserver = account.$cpfLibraryUnlocked.combineLatest(account.$appleLibraryUnlocked).dropFirst()
            .removeDuplicates { $0 == $1 }.receive(on: DispatchQueue.main).sink { [weak self] _ in
                self?.refreshLockedSoundFonts()
                self?.syncDrummerEngine()
            }
        let inbox = midiInbox
        let drummer = drummerRealtime
        let deliver: @Sendable () -> Void = { [weak self] in
            DispatchQueue.main.async { self?.receiveMIDIBatch(inbox.drain()) }
        }
        engine.onMidiControl = { [weak self] slot, device, channel, cc, value in
            // Bronze Drummer: pedal e peças por CC tocam já aqui; a tela só acende depois.
            let played = drummer.control(channel: channel, cc: cc, value: value)
            if !played.isEmpty { DispatchQueue.main.async { self?.applyDrummerRealtime(played) } }
            if inbox.push(.control(slot: slot, device: device, channel: channel, cc: cc, value: value)) { deliver() }
        }
        engine.onMidiPitch = { slot, _, _, value in
            if inbox.push(.pitch(slot: slot, value: value)) { deliver() }
        }
        engine.onMidiProgram = { [weak self] _, device, channel, program in
            DispatchQueue.main.async { self?.receiveProgram(device: device, channel: channel, program: program) }
        }
        #if targetEnvironment(macCatalyst)
        // Teclado do computador toca como o teclado da tela (igual ao Windows).
        BronzeAppWindow.noteHandler = { [weak self] note, pressed in
            self?.setKeyboardNote(note, pressed: pressed, velocity: pressed ? 110 : 0)
        }
        #endif
        engine.onMidiNote = { [weak self, engine] slot, device, channel, note, velocity in
            // Modo Learn Note: a nota do preset só troca o preset (o motor já não tocou ela).
            if engine.isNoteOnBlocked(fromDevice: device, channel: channel, note: note, velocity: velocity) {
                DispatchQueue.main.async { self?.receivePresetNote(device: device, channel: channel, note: note, velocity: velocity) }
                return
            }
            // Bronze Drummer: a batida sai já aqui, na thread do MIDI; a tela só acende a peça depois.
            let played = drummer.note(channel: channel, note: note, velocity: velocity)
            DispatchQueue.main.async {
                guard let self else { return }
                self.receivePresetNote(device: device, channel: channel, note: note, velocity: velocity)
                self.midiKeyboard.receive(device: device, channel: channel, note: note, velocity: velocity)
                self.publishMIDIKeyboard()
                self.receiveChordNote(slot: slot, note: note, velocity: velocity)
                self.receiveLearnNote(channel: channel, note: note, velocity: velocity)
                self.receiveDrummerNote(channel: channel, note: note, velocity: velocity, played: played)
            }
        }
        engine.onMidiDevicesChanged = { [weak self] in
            DispatchQueue.main.async { self?.refreshMidiDevices() }
        }
        lifecycleObserver = NotificationCenter.default.addObserver(
            forName: .bronzeKeysReleaseTouches,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            Task { @MainActor in self?.prepareForBackground() }
        }
        disconnectObserver = NotificationCenter.default.addObserver(forName: .bronzeKeysStopAllNotes, object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in self?.panic() }
        }
        #if !targetEnvironment(macCatalyst)
        guard !engine.isHosted else { return }
        routeObserver = NotificationCenter.default.addObserver(forName: AVAudioSession.routeChangeNotification,
            object: AVAudioSession.sharedInstance(), queue: .main) { [weak self] notification in
            guard let raw = notification.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt,
                  let reason = AVAudioSession.RouteChangeReason(rawValue: raw) else { return }
            switch reason {
            case .newDeviceAvailable, .oldDeviceUnavailable, .routeConfigurationChange, .override, .wakeFromSleep:
                Task { @MainActor in self?.scheduleRouteRefresh() }
            default: break
            }
        }
        interruptionObserver = NotificationCenter.default.addObserver(forName: AVAudioSession.interruptionNotification,
            object: AVAudioSession.sharedInstance(), queue: .main) { [weak self] notification in
            guard let raw = notification.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  let type = AVAudioSession.InterruptionType(rawValue: raw) else { return }
            let options = AVAudioSession.InterruptionOptions(rawValue:
                notification.userInfo?[AVAudioSessionInterruptionOptionKey] as? UInt ?? 0)
            let wasSuspended = notification.userInfo?[AVAudioSessionInterruptionWasSuspendedKey] as? Bool == true
            Task { @MainActor in
                guard let self else { return }
                if type == .began && !wasSuspended {
                    self.audioInterrupted = true
                    self.routeRefresh?.cancel()
                } else {
                    self.audioInterrupted = false
                    if wasSuspended || options.contains(.shouldResume) { self.scheduleRouteRefresh() }
                }
            }
        }
        foregroundObserver = NotificationCenter.default.addObserver(forName: .bronzeKeysForeground,
            object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in self?.scheduleRouteRefresh() }
        }
        engineConfigurationObserver = NotificationCenter.default.addObserver(forName: .AVAudioEngineConfigurationChange,
            object: nil, queue: .main) { [weak self] _ in
            Task { @MainActor in self?.scheduleRouteRefresh() }
        }
        #endif
    }

    deinit {
        meterTimer?.invalidate()
        #if targetEnvironment(macCatalyst)
        audioWatchdog?.invalidate()
        #endif
        if let disconnectObserver { NotificationCenter.default.removeObserver(disconnectObserver) }
        if let lifecycleObserver { NotificationCenter.default.removeObserver(lifecycleObserver) }
        #if !targetEnvironment(macCatalyst)
        if let routeObserver { NotificationCenter.default.removeObserver(routeObserver) }
        if let interruptionObserver { NotificationCenter.default.removeObserver(interruptionObserver) }
        if let foregroundObserver { NotificationCenter.default.removeObserver(foregroundObserver) }
        if let engineConfigurationObserver { NotificationCenter.default.removeObserver(engineConfigurationObserver) }
        routeRefresh?.cancel()
        #endif
        engine.stop()
    }

    #if !targetEnvironment(macCatalyst)
    private func scheduleRouteRefresh() {
        guard engineState == .ready, !audioInterrupted else { return }
        routeRefresh?.cancel()
        routeRefresh = Task { [weak self] in
            do { try await Task.sleep(nanoseconds: 100_000_000) } catch { return }
            guard let self, self.engineState == .ready, !self.audioInterrupted else { return }
            let engine = self.engine
            self.audioQueue.async {
                let defaults = UserDefaults.standard
                let frames = defaults.integer(forKey: "bronze.audioBuffer")
                let rate = defaults.integer(forKey: "bronze.sampleRate")
                if !engine.refreshAudioRoute(withBufferFrames: [64, 128, 256, 512].contains(frames) ? frames : 256,
                                             sampleRate: rate == 44100 ? 44100 : 48000) {
                    NSLog("[BronzeAudio] %@", engine.lastAudioErrorMessage)
                }
            }
        }
    }
    #endif

    #if targetEnvironment(macCatalyst)
    /// No Mac o AVAudioEngine para sozinho quando a saída muda (fone, placa,
    /// AirPlay, outro app ou o Mac dormindo). Parado, ele deixa de consumir os
    /// comandos e os presets falham na ativação final. Reabre a saída sozinho.
    private func startMacAudioWatchdog() {
        guard !engine.isHosted else { return }
        audioWatchdog?.invalidate()
        audioWatchdog = Timer.scheduledTimer(withTimeInterval: 1.5, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.checkMacAudioOutput() }
        }
    }

    private func checkMacAudioOutput() {
        guard engineState == .ready, !audioWatchdogBusy else { return }
        audioWatchdogBusy = true
        let engine = self.engine
        audioQueue.async { [weak self] in
            if !engine.audioOutputReady() {
                let defaults = UserDefaults.standard
                let frames = defaults.integer(forKey: "bronze.audioBuffer")
                let rate = defaults.integer(forKey: "bronze.sampleRate")
                NSLog("[BronzeAudio] saída parada (%@): reabrindo", engine.lastAudioErrorMessage)
                if !engine.refreshAudioRoute(withBufferFrames: [64, 128, 256, 512].contains(frames) ? frames : 256,
                                             sampleRate: rate == 44100 ? 44100 : 48000) {
                    NSLog("[BronzeAudio] %@", engine.lastAudioErrorMessage)
                }
            }
            DispatchQueue.main.async { self?.audioWatchdogBusy = false }
        }
    }
    #endif

    func start() {
        guard engineState == .idle else { return }
        engineState = .starting
        let engine = self.engine
        audioQueue.async { [weak self] in
            let savedBuffer = UserDefaults.standard.integer(forKey: "bronze.audioBuffer")
            let savedRate = UserDefaults.standard.integer(forKey: "bronze.sampleRate")
            let started = engine.start(withBufferFrames: [64, 128, 256, 512].contains(savedBuffer) ? savedBuffer : 256, sampleRate: savedRate == 44100 ? 44100 : 48000)
            let message = engine.lastAudioErrorMessage
            DispatchQueue.main.async {
                guard let self else { return }
                if started && self.hostRestartPending {
                    self.hostRestartPending = false
                    if abs(engine.effectiveSampleRate - engine.hostSampleRate) >= 0.5 {
                        self.engineState = .ready
                        self.restartHostedEngine()
                        return
                    }
                }
                if started {
                    self.engineState = .ready
                    _ = engine.applyOrganFactoryDefaults()
                    engine.setMidiInputEnabled(true)
                    self.refreshMidiDevices()
                    self.startMeters()
                    #if targetEnvironment(macCatalyst)
                    self.startMacAudioWatchdog()
                    #endif
                    self.restoreSession()
                    self.refreshUserSoundFonts()
                    self.loadBundledEffects()
                    self.drummerEngine.reset()
                    self.syncDrummerEngine()
                    self.sentVocoders = Array(repeating: nil, count: BronzePlayerLayout.moduleCount)
                    self.syncVocoderEngine()
                } else {
                    self.engineState = .failed(message.isEmpty
                        ? "Não foi possível iniciar o áudio nativo."
                        : message)
                }
            }
        }
    }

    private var hostRestartPending = false

    /// A DAW definiu (ou trocou) a taxa de amostragem do Audio Unit.
    func hostRenderFormatChanged() {
        guard engine.isHosted else { return }
        switch engineState {
        case .idle: start()
        case .starting: hostRestartPending = true
        case .ready, .failed:
            if case .ready = engineState, abs(engine.effectiveSampleRate - engine.hostSampleRate) < 0.5 { return }
            restartHostedEngine()
        }
    }

    private func restartHostedEngine() {
        saveSessionNow(); stopSelectedTrack(); stopPerformanceNotes()
        meterTimer?.invalidate(); meterTimer = nil
        engineState = .starting
        let engine = self.engine
        audioQueue.async { [weak self] in
            engine.stop()
            DispatchQueue.main.async {
                guard let self else { return }
                self.readyFX.removeAll(); self.loopDurations.removeAll(); self.bundledEffectsReady = false
                self.engineState = .idle
                self.start()
            }
        }
    }

    func retry() {
        engine.stop()
        engineState = .idle
        start()
    }

    func suspendForLogout() {
        catalogDownloadTask?.cancel()
        saveSessionNow(); stopSelectedTrack(); stopPerformanceNotes(); engine.stopAllNotes()
        midiKeyboard.clear(); publishMIDIKeyboard()
        meterTimer?.invalidate(); meterTimer = nil
        #if targetEnvironment(macCatalyst)
        audioWatchdog?.invalidate(); audioWatchdog = nil
        #endif
        engine.setMidiInputEnabled(false)
        // Keep the allocated runtime until its queued control work finishes.
        let engine = self.engine
        audioQueue.async { [weak self] in
            engine.stop()
            DispatchQueue.main.async {
                self?.engineState = .idle; self?.readyFX.removeAll(); self?.loopDurations.removeAll()
                self?.bundledEffectsReady = false
            }
        }
    }

    func refreshMidiDevices() {
        mx61Banks.removeAll()
        queuedMIDIPreset = nil
        // Reconnecting inputs can discard a pending note-off from the old source.
        midiKeyboard.clear(); publishMIDIKeyboard()
        let values = engine.listMidiDevices()
        midiDevices = values.compactMap { value in
            guard let id = value["id"], let name = value["name"] else { return nil }
            return MidiDevice(id: id, name: name)
        }
        let selected: [Any] = UserDefaults.standard.stringArray(forKey: "bronze.midiDevices") ?? Array(midiDevices.prefix(3).map(\.id))
        engine.setMidiDeviceIds(selected)
    }

    func midiSlotName(_ slot: Int) -> String {
        let selected = UserDefaults.standard.stringArray(forKey: "bronze.midiDevices") ?? Array(midiDevices.prefix(3).map(\.id))
        guard selected.indices.contains(slot), !selected[slot].isEmpty else { return "Nenhum" }
        return midiDevices.first(where: { $0.id == selected[slot] })?.name ?? "Não conectado"
    }

    func clearSoundFont(_ index: Int) {
        guard BronzePlayerLayout.isNormal(index), !isApplyingSnapshot, loadingSoundFontModule == nil, !updatingEffects else { return }
        if moduleEnabled[index] { toggleModuleEnabled(index) }
        engine.unloadSoundFont(fromModule: index)
        moduleEnvelopes[index].selectSound(drum: false)
        moduleSoundFonts[index] = nil
        // O Bronze Drummer não é um SF2 do módulo: o Clean também tira o kit (o salvo continua guardado).
        drummerKits[index] = nil
        moduleVocoders[index] = nil
    }

    func setModuleFader(_ moduleIndex: Int, value: Double) {
        guard moduleIsAvailable(moduleIndex), value.isFinite else { return }
        let value = min(BronzeModuleGain.maximumValue, max(0, value))
        let db = Float(BronzeModuleGain.decibels(value))
        guard engine.setModuleGainDb(db, moduleIndex: moduleIndex) else {
            controlError = "Não foi possível alterar o volume. Tente novamente."
            return
        }
        quietUpdate = true
        defer { quietUpdate = false }
        moduleFaders[moduleIndex] = value
        let bank = activePreset.map { $0 / 16 } ?? presetBank
        if workspace.bankFaders?[bank]?.mode.sharesVolumes == true {
            workspace.bankFaders?[bank]?.volumes[moduleIndex] = value
        }
    }

    func moduleIsAvailable(_ index: Int) -> Bool {
        moduleEnabled.indices.contains(index) && (index != 6 || !liteMode)
    }

    func setLiteMode(_ enabled: Bool) {
        guard enabled != liteMode else { return }
        liteMode = enabled
        refreshDrummerRealtime()
        UserDefaults.standard.set(enabled, forKey: BronzePerformanceKeyboardView.liteModeKey)
        NotificationCenter.default.post(name: .bronzeLiteModeChanged, object: nil)
        if enabled {
            if soloModule == 6 { applyModuleActivation(moduleEnabled, solo: nil) }
            if rangeLearnModule == 6 { rangeLearnModule = nil }
        }
        let engine = self.engine
        audioQueue.async { engine.setLiteMode(enabled) }
        preparePresetSounds()
    }

    func selectModule(_ index: Int) {
        guard moduleIsAvailable(index) else { return }
        selectedModule = index
        page = .modules
    }

    func moduleReceivesNotes(_ index: Int) -> Bool {
        guard moduleIsAvailable(index) else { return false }
        return soloModule.map { $0 == index } ?? moduleEnabled[index]
    }

    func toggleModuleEnabled(_ index: Int) {
        guard moduleIsAvailable(index) else { return }
        var next = moduleEnabled
        // OFF no módulo em Solo encerra o Solo e desliga esse módulo.
        if soloModule == index {
            next[index] = false
            applyModuleActivation(next, solo: nil)
        } else {
            next[index].toggle()
            applyModuleActivation(next, solo: soloModule)
        }
    }

    func toggleModuleSolo(_ index: Int) {
        guard moduleIsAvailable(index) else { return }
        // O Solo não altera os ON/OFF memorizados: ao sair, eles voltam.
        applyModuleActivation(moduleEnabled, solo: soloModule == index ? nil : index)
    }

    private func applyModuleActivation(_ enabled: [Bool], solo: Int?) {
        let mask = enabled.indices.reduce(0) { result, index in
            let receivesNotes = solo.map { $0 == index } ?? enabled[index]
            return receivesNotes ? result | (1 << index) : result
        }
        guard engine.setModuleEnabledMask(mask) else {
            controlError = "Não foi possível alterar ON/OFF ou Solo. Tente novamente."
            return
        }
        moduleEnabled = enabled
        soloModule = solo
    }

    func refreshUserSoundFonts() {
        audioQueue.async { [weak self] in
            do {
                let entries = try Self.readUserSoundFonts()
                DispatchQueue.main.async {
                    guard let self, self.userSoundFonts != entries else { return }
                    self.userSoundFonts = entries
                }
            } catch {
                DispatchQueue.main.async {
                    self?.controlError = "Não foi possível abrir a biblioteca local: \(error.localizedDescription)"
                }
            }
        }
    }

    /// Sem a biblioteca desbloqueada, User guarda no máximo 10 SF2: para colocar outro, apaga-se um.
    static let lockedUserSoundFontLimit = 10
    static let lockedUserSoundFontMessage = "Sem a biblioteca desbloqueada, User aceita até 10 SF2. Apague um SF2 (segure o botão dele) para adicionar outro."
    func userSoundFontLimitReached(libraryUnlocked: Bool) -> Bool {
        !libraryUnlocked && userOnlySoundFonts.count >= Self.lockedUserSoundFontLimit
    }

    func importSoundFont(_ source: URL, moduleIndex: Int, catalogSound: BronzeCatalogSound? = nil, libraryUnlocked: Bool = true,
                         completion: @escaping () -> Void = {}) {
        guard source.pathExtension.lowercased() == "sf2" else {
            controlError = "Selecione um arquivo .sf2."
            completion()
            return
        }
        guard catalogSound != nil || !userSoundFontLimitReached(libraryUnlocked: libraryUnlocked) else {
            controlError = Self.lockedUserSoundFontMessage
            completion()
            return
        }
        loadLibrarySoundFont(moduleIndex: moduleIndex, catalogSound: catalogSound, importing: true, completion: completion) {
            let scoped = source.startAccessingSecurityScopedResource()
            defer { if scoped { source.stopAccessingSecurityScopedResource() } }
            let directory = try Self.soundFontDirectory().appendingPathComponent(UUID().uuidString, isDirectory: true)
            let destination = directory.appendingPathComponent(source.lastPathComponent)
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            do {
                try FileManager.default.copyItem(at: source, to: destination)
                return UserSoundFont(url: destination)
            } catch {
                try? FileManager.default.removeItem(at: directory)
                throw error
            }
        }
    }

    /// `vocoder`: o timbre vira o som do Vocoder que está no módulo (aba Biblioteca dele). Pela
    /// biblioteca normal, o timbre entra no lugar do Vocoder.
    func selectUserSoundFont(_ entry: UserSoundFont, moduleIndex: Int, catalogSound: BronzeCatalogSound? = nil, vocoder: Bool = false) {
        guard userSoundFonts.contains(entry) else { return }
        var keep = vocoder && isVocoder(moduleIndex) ? moduleVocoders[moduleIndex] : nil
        keep?.carrier = BronzeVocoder.libraryCarrier
        loadLibrarySoundFont(moduleIndex: moduleIndex, catalogSound: catalogSound, vocoder: keep) { entry }
    }

    private func loadLibrarySoundFont(moduleIndex: Int, catalogSound: BronzeCatalogSound?, importing: Bool = false, vocoder: BronzeVocoder? = nil,
                                      completion: @escaping () -> Void = {}, makeFont: @escaping () throws -> UserSoundFont) {
        guard BronzePlayerLayout.isNormal(moduleIndex), loadingSoundFontModule == nil,
              !isApplyingSnapshot, !updatingEffects, !backupBusy, engineState == .ready else {
            controlError = "Aguarde o motor ficar pronto para selecionar o timbre."
            completion()
            return
        }
        let previous = moduleSnapshot()
        let previousSound = self.catalogSound(forModule: moduleIndex)
        let userDefaults = catalogSound == nil ? userSoundDefaults(moduleIndex: moduleIndex) : nil
        let engine = self.engine, solo = soloModule, bpm = tempo
        let numerator = timeSignatureNumerator, denominator = timeSignatureDenominator
        loadingSoundFontModule = moduleIndex
        isApplyingSnapshot = true
        downloadedSoundID = nil
        controlError = nil
        audioQueue.async { [weak self] in
            let result = Result { () -> ([BronzeModuleSnapshot], [UserSoundFont?], UserSoundFont) in
                let entry = try makeFont()
                do {
                    var target = previous
                    target[moduleIndex] = previous[moduleIndex].selectingLibrarySound(
                        key: entry.id, sound: catalogSound, previousSound: previousSound, moduleIndex: moduleIndex,
                        userDefaults: userDefaults)
                    target[moduleIndex].vocoder = vocoder
                    let fonts = try Self.applySnapshot(target, previous: previous, solo: solo, tempo: bpm,
                        numerator: numerator, denominator: denominator, engine: engine, store: BronzeSessionStore.applicationStore())
                    return (target, fonts, entry)
                } catch {
                    if importing { try? FileManager.default.removeItem(at: entry.url.deletingLastPathComponent()) }
                    throw error
                }
            }
            DispatchQueue.main.async {
                defer { completion() }
                guard let self else { return }
                self.isApplyingSnapshot = false
                switch result {
                case .success(let (modules, fonts, entry)):
                    self.adoptModules(modules, fonts: fonts, solo: solo)
                    if importing {
                        self.userSoundFonts.append(entry)
                        if let sound = catalogSound {
                            var downloads = self.workspace.catalogDownloads ?? [:]
                            downloads[sound.id] = entry.id
                            self.workspace.catalogDownloads = downloads
                            var installs = self.workspace.catalogInstalls ?? [:]
                            installs[sound.id] = BronzeCatalogInstall(version: sound.version, objectKey: sound.objectKey)
                            self.workspace.catalogInstalls = installs
                            self.downloadedSoundID = sound.id
                        }
                    }
                case .failure(let error):
                    self.controlError = error.localizedDescription
                }
                self.loadingSoundFontModule = nil
            }
        }
    }

    nonisolated private static func soundFontDirectory() throws -> URL {
        try BronzeSessionStore.applicationStore().soundFontDirectory
    }

    private func indexSoundFonts() {
        soundFontsByKey = Dictionary(userSoundFonts.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first })
        let downloads = workspace.catalogDownloads ?? [:]
        catalogIDsByFontKey = Dictionary(downloads.map { ($0.value, $0.key) }, uniquingKeysWith: { first, _ in first })
        userOnlySoundFonts = userSoundFonts.filter { catalogIDsByFontKey[$0.id] == nil }
        userOnlySoundFontBytes = userOnlySoundFonts.reduce(0) { $0 + $1.byteSize }
        refreshPedalNoiseFonts()
        refreshLockedSoundFonts()
        DispatchQueue.main.async { [weak self] in self?.retireOutdatedLibraryFonts() }
    }

    /// Recomputes the downloaded library sounds this device may not play and, when that
    /// changes, reloads the current preset so they stop (or start) sounding at once.
    private func refreshLockedSoundFonts() {
        let locked = Set(catalogIDsByFontKey.compactMap { key, soundID -> String? in
            guard let sound = account.sound(withID: soundID) else { return nil }
            return account.canAccess(sound) ? nil : key
        })
        guard Self.lockedSoundFonts.replace(locked), let active = activePreset, presets.indices.contains(active) else { return }
        recallPreset(active, replacement: presets[active], forceReload: true)
    }

    // Uma versão nova de um timbre da biblioteca fica num arquivo novo. O antigo
    // perdia o registro de download e aparecia em User como se fosse um SF2 do
    // usuário. Aqui presets e módulos passam para o arquivo novo e o antigo é
    // apagado. Sem lista explícita, procura arquivos antigos que ficaram para
    // trás: mesmo nome de arquivo de um timbre da biblioteca já baixado.
    private func retireOutdatedLibraryFonts(_ explicit: [String: String]? = nil) {
        guard persistenceAvailable, !backupBusy, !isApplyingSnapshot, loadingSoundFontModule == nil,
              !updatingEffects, catalogDownloadTask == nil else { return }
        var replacements = explicit ?? [:]
        if explicit == nil {
            let current = Dictionary((workspace.catalogDownloads ?? [:]).values.compactMap { key -> (String, String)? in
                soundFontsByKey[key] == nil ? nil : (URL(fileURLWithPath: key).lastPathComponent, key)
            }, uniquingKeysWith: { first, _ in first })
            for font in userOnlySoundFonts {
                if let next = current[font.url.lastPathComponent] { replacements[font.id] = next }
            }
        }
        replacements = replacements.filter { $0.key != $0.value && soundFontsByKey[$0.value] != nil }
        guard !replacements.isEmpty else { return }
        storeActivePreset()
        var updated = presets
        for preset in updated.indices {
            guard var modules = updated[preset].modules else { continue }
            var changed = false
            for index in modules.indices {
                if let key = modules[index].soundFontKey, let next = replacements[key] {
                    modules[index].soundFontKey = next; changed = true
                }
            }
            if changed { updated[preset].modules = modules }
        }
        presets = updated
        let remove = { [weak self] in
            guard let self else { return }
            do { try self.removeLibrarySoundFonts(Set(replacements.keys)) }
            catch { NSLog("[BronzeLibrary] Could not remove an outdated sound: %@", error.localizedDescription) }
            self.saveSessionNow()
        }
        let live = moduleSoundFonts.contains { font in font.map { replacements[$0.id] != nil } ?? false }
        guard live else { remove(); return }
        // O módulo ainda toca o arquivo antigo: recarrega o preset com o novo e
        // só depois apaga o antigo. Sem preset ativo, tenta de novo mais tarde.
        guard let active = activePreset, presets.indices.contains(active) else { return }
        recallPreset(active, replacement: presets[active], forceReload: true, onApplied: remove)
    }

    // Timbres do catálogo que aceitam Pedal Noise (Grand Piano e Upright) e
    // Release Noise (Grand Piano, Upright e as faixas Grand Pianos e Upright da Premium).
    func refreshPedalNoiseFonts() {
        let names = Dictionary(account.categories.map { ($0.id, $0.name.lowercased()) }, uniquingKeysWith: { first, _ in first })
        BronzePedalNoise.setFontKeys(Set(catalogIDsByFontKey.compactMap { key, soundID in
            guard let sound = account.sound(withID: soundID) else { return nil }
            return BronzePedalNoise.accepts(categoryID: sound.categoryID, categoryName: names[sound.categoryID] ?? "",
                section: sound.section) ? key : nil
        }))
        BronzeReleaseNoise.setFontKeys(Set(catalogIDsByFontKey.compactMap { key, soundID in
            guard let sound = account.sound(withID: soundID) else { return nil }
            return BronzeReleaseNoise.accepts(categoryID: sound.categoryID, categoryName: names[sound.categoryID] ?? "",
                section: sound.section) ? key : nil
        }))
        BronzeFelt.setFontKeys(Set(catalogIDsByFontKey.compactMap { key, soundID in
            guard let sound = account.sound(withID: soundID) else { return nil }
            return BronzeFelt.accepts(categoryID: sound.categoryID, categoryName: names[sound.categoryID] ?? "",
                section: sound.section) ? key : nil
        }))
    }

    func releaseNoiseAvailable(_ index: Int) -> Bool {
        guard BronzeReleaseNoise.module(index), let sound = catalogSound(forModule: index) else { return false }
        let name = account.categories.first { $0.id == sound.categoryID }?.name.lowercased() ?? ""
        return BronzeReleaseNoise.accepts(categoryID: sound.categoryID, categoryName: name, section: sound.section)
    }

    func feltAvailable(_ index: Int) -> Bool {
        guard BronzeReleaseNoise.module(index), let sound = catalogSound(forModule: index) else { return false }
        let name = account.categories.first { $0.id == sound.categoryID }?.name.lowercased() ?? ""
        return BronzeFelt.accepts(categoryID: sound.categoryID, categoryName: name, section: sound.section)
    }

    func pedalNoiseAvailable(_ index: Int) -> Bool {
        guard BronzePlayerLayout.isSampleModule(index), let sound = catalogSound(forModule: index) else { return false }
        let name = account.categories.first { $0.id == sound.categoryID }?.name.lowercased() ?? ""
        return BronzePedalNoise.accepts(categoryID: sound.categoryID, categoryName: name, section: sound.section)
    }

    private func resendPedalNoise() {
        refreshPedalNoiseFonts()
        guard engineState == .ready, !isApplyingSnapshot else { return }
        for index in BronzePlayerLayout.normalModuleIDs {
            _ = Self.sendPerformance(modulePerformance[index], moduleIndex: index,
                fontKey: moduleSoundFonts[index]?.id, engine: engine)
        }
    }

    func catalogFont(_ id: String) -> UserSoundFont? {
        guard let key = workspace.catalogDownloads?[id] else { return nil }
        return soundFontsByKey[key]
    }

    /// Only the six instrument modules hold a sound font; Organ (6) and the
    /// Bronze Synth (7) have none, so their index must not reach the array.
    func soundFont(forModule index: Int) -> UserSoundFont? {
        moduleSoundFonts.indices.contains(index) ? moduleSoundFonts[index] : nil
    }

    // Timbres User (SF2 do usuário) herdam a configuração da categoria Grand Piano.
    func userSoundDefaults(moduleIndex: Int) -> BronzeModuleSettings? {
        let category = account.categories.first { $0.name.trimmingCharacters(in: .whitespaces).lowercased() == "grand piano" }
            ?? account.categories.first { $0.id == "category-01" }
        return category?.moduleDefaults(moduleIndex: moduleIndex)
    }

    // Padrão do timbre que está no módulo: o da biblioteca ou, para User, o do Grand Piano.
    func timbreDefaults(moduleIndex: Int) -> BronzeModuleSettings? {
        if let sound = catalogSound(forModule: moduleIndex) { return sound.moduleDefaults(moduleIndex: moduleIndex) }
        return soundFont(forModule: moduleIndex) == nil ? nil : userSoundDefaults(moduleIndex: moduleIndex)
    }

    func catalogSound(forModule index: Int) -> BronzeCatalogSound? {
        guard let key = soundFont(forModule: index)?.id, let soundID = catalogIDsByFontKey[key] else { return nil }
        return account.sound(withID: soundID)
    }

    func catalogNeedsUpdate(_ sound: BronzeCatalogSound) -> Bool {
        !sound.objectKey.isEmpty && workspace.catalogInstalls?[sound.id]?.matches(sound) != true
    }

    func downloadCatalogSounds(_ sounds: [BronzeCatalogSound], account: BronzeNativeAccount) {
        catalogDownloadError = nil
        guard !backupBusy else { catalogDownloadError = "Aguarde o backup terminar para baixar os timbres."; return }
        guard persistenceAvailable else {
            catalogDownloadError = controlError ?? "O salvamento da sessão está indisponível. Feche e abra o app para tentar novamente; os timbres salvos serão mantidos."
            return
        }
        var seen = Set<String>()
        let remaining = sounds.filter { account.canAccess($0) && seen.insert($0.id).inserted && !catalogDownloadQueued($0.id) && (catalogFont($0.id) == nil || catalogNeedsUpdate($0)) }
        guard !remaining.isEmpty else { return }
        catalogDownloadQueue.append(contentsOf: remaining)
        if catalogDownloadTask != nil { catalogDownloadTotal += remaining.count; return }
        catalogDownloadTotal = remaining.count; catalogDownloadCompleted = 0
        catalogDownloadName = remaining.first?.name
        catalogDownloadID = remaining.first?.id
        setCatalogDownloadProgress(BronzeDownloadProgress())
        catalogDownloadTask = Task {
            defer {
                catalogDownloadQueue.removeAll(); catalogDownloadName = nil; catalogDownloadID = nil; catalogDownloadInstalling = false; catalogDownloadTask = nil
                let replaced = pendingLibraryReplacements; pendingLibraryReplacements = [:]
                if !replaced.isEmpty { retireOutdatedLibraryFonts(replaced) }
                retireOutdatedLibraryFonts()
            }
            do {
                while !catalogDownloadQueue.isEmpty {
                    let sound = catalogDownloadQueue.removeFirst()
                    try Task.checkCancellation()
                    catalogDownloadName = sound.name; catalogDownloadID = sound.id
                    catalogDownloadInstalling = false
                    setCatalogDownloadProgress(BronzeDownloadProgress())
                    let url = try await account.download(sound) { [weak self] received, expected in
                        guard let self, self.catalogDownloadID == sound.id, !self.catalogDownloadInstalling else { return }
                        var next = self.catalogDownloadProgress
                        next.record(received: received, expected: expected)
                        self.setCatalogDownloadProgress(next)
                    }
                    defer { account.discardDownload(url) }
                    try Task.checkCancellation()
                    catalogDownloadInstalling = true
                    try await installCatalogDownload(url, sound: sound)
                    catalogDownloadCompleted += 1
                    setCatalogDownloadProgress(BronzeDownloadProgress())
                }
            } catch is CancellationError { }
            catch { if !Task.isCancelled { catalogDownloadError = "\(catalogDownloadName ?? "Timbre"): \(error.localizedDescription)" } }
        }
    }

    func removeCatalogSounds(_ sounds: [BronzeCatalogSound]) {
        guard !backupBusy, !isApplyingSnapshot, loadingSoundFontModule == nil, !updatingEffects,
              catalogDownloadTask == nil else {
            catalogDownloadError = "Aguarde a operação atual terminar para apagar os timbres."
            return
        }
        catalogDownloadError = nil
        do {
            try removeLibrarySoundFonts(Set(sounds.compactMap { catalogFont($0.id)?.id }))
        } catch { catalogDownloadError = "Não foi possível apagar o timbre: \(error.localizedDescription)" }
    }

    func removeUserSoundFont(_ font: UserSoundFont) {
        // Um download da biblioteca em andamento não impede apagar um SF2 do usuário.
        guard !backupBusy, !isApplyingSnapshot, loadingSoundFontModule == nil, !updatingEffects else {
            controlError = "Aguarde a operação atual terminar e tente apagar o SF2 de novo."
            return
        }
        guard userOnlySoundFonts.contains(where: { $0.id == font.id }) else { return }
        do { try removeLibrarySoundFonts([font.id]) }
        catch { controlError = "Não foi possível apagar o SF2: \(error.localizedDescription)" }
    }

    private func removeLibrarySoundFonts(_ keys: Set<String>) throws {
        guard !keys.isEmpty else { return }
        for key in keys { try BronzeSessionStore.validateSoundFontKey(key) }
        let directory = try Self.soundFontDirectory()
        var removed = Set<String>()
        defer { forgetRemovedSoundFonts(removed) }
        for key in keys {
            let file = directory.appendingPathComponent(key)
            if FileManager.default.fileExists(atPath: file.path) { try FileManager.default.removeItem(at: file) }
            removed.insert(key)
        }
    }

    private func forgetRemovedSoundFonts(_ keys: Set<String>) {
        guard !keys.isEmpty else { return }
        for index in moduleSoundFonts.indices {
            if let key = moduleSoundFonts[index]?.id, keys.contains(key) { clearSoundFont(index) }
        }
        var updatedPresets = presets
        for preset in updatedPresets.indices {
            guard var modules = updatedPresets[preset].modules else { continue }
            for index in modules.indices {
                guard let key = modules[index].soundFontKey, keys.contains(key) else { continue }
                modules[index].envelope.selectSound(drum: false)
                modules[index].soundFontKey = nil
                modules[index].enabled = false
            }
            updatedPresets[preset].modules = modules
        }
        presets = updatedPresets
        var updatedWorkspace = workspace
        // Presets favoritos perdem o timbre apagado, como os presets.
        updatedWorkspace.presetFavorites = workspace.presetFavorites?.map { favorite in
            var favorite = favorite
            favorite.preset.modules = favorite.preset.modules?.map { module in
                guard let key = module.soundFontKey, keys.contains(key) else { return module }
                var module = module
                module.envelope.selectSound(drum: false); module.soundFontKey = nil; module.enabled = false
                return module
            }
            return favorite
        }
        for (id, key) in workspace.catalogDownloads ?? [:] where keys.contains(key) {
            updatedWorkspace.catalogDownloads?[id] = nil
            updatedWorkspace.catalogInstalls?[id] = nil
            if downloadedSoundID == id { downloadedSoundID = nil }
        }
        workspace = updatedWorkspace
        userSoundFonts.removeAll { keys.contains($0.id) }
        saveSessionNow()
    }

    func cancelCatalogDownload() { catalogDownloadTask?.cancel() }

    private func installCatalogDownload(_ source: URL, sound: BronzeCatalogSound) async throws {
        guard !backupBusy else { throw BronzeSessionError.invalid }
        // Downloading a library never loads a bank or changes the current sound.
        let directory = try Self.soundFontDirectory().appendingPathComponent(UUID().uuidString, isDirectory: true)
        let destination = directory.appendingPathComponent(source.lastPathComponent)
        do {
            try await Task.detached(priority: .utility) {
                try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                try FileManager.default.copyItem(at: source, to: destination)
            }.value
            try Task.checkCancellation()
            guard !backupBusy else { throw BronzeSessionError.invalid }
            var downloads = workspace.catalogDownloads ?? [:]
            let previousKey = downloads[sound.id]
            downloads[sound.id] = directory.lastPathComponent + "/" + destination.lastPathComponent
            var installs = workspace.catalogInstalls ?? [:]
            installs[sound.id] = BronzeCatalogInstall(version: sound.version, objectKey: sound.objectKey)
            workspace.catalogDownloads = downloads; workspace.catalogInstalls = installs
            userSoundFonts.append(UserSoundFont(url: destination))
            downloadedSoundID = sound.id
            saveSessionNow()
            if let previousKey, let next = downloads[sound.id], previousKey != next { pendingLibraryReplacements[previousKey] = next }
        } catch {
            try? FileManager.default.removeItem(at: directory)
            throw error
        }
    }

    func clearDownloadHighlight() { downloadedSoundID = nil }

    nonisolated private static func readUserSoundFonts() throws -> [UserSoundFont] {
        let root = try soundFontDirectory()
        guard FileManager.default.fileExists(atPath: root.path) else { return [] }
        let directories = try FileManager.default.contentsOfDirectory(at: root,
            includingPropertiesForKeys: [.isDirectoryKey], options: [.skipsHiddenFiles])
        var entries: [UserSoundFont] = []
        for directory in directories where UUID(uuidString: directory.lastPathComponent) != nil {
            let files = try FileManager.default.contentsOfDirectory(at: directory,
                includingPropertiesForKeys: [.isRegularFileKey, .fileSizeKey], options: [.skipsHiddenFiles])
            for file in files where file.pathExtension.lowercased() == "sf2" {
                let metadata = try file.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey])
                if metadata.isRegularFile == true { entries.append(UserSoundFont(url: file, byteSize: metadata.fileSize)) }
            }
        }
        return entries.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    func envelopeValue(_ parameter: EnvelopeParameter, moduleIndex: Int) -> Double {
        guard moduleEnvelopes.indices.contains(moduleIndex) else { return 0 }
        let envelope = moduleEnvelopes[moduleIndex]
        switch parameter {
        case .attack: return envelope.attackMs / 15_000
        case .release: return envelope.releaseMs / 25_000
        case .hold: return envelope.holdMs / 15_000
        case .decay: return envelope.decayMs / 25_000
        case .sustain: return (envelope.sustainDb + 60) / 60
        }
    }

    func envelopeValueText(_ parameter: EnvelopeParameter, moduleIndex: Int) -> String {
        guard moduleEnvelopes.indices.contains(moduleIndex) else { return "—" }
        let envelope = moduleEnvelopes[moduleIndex]
        switch parameter {
        case .attack: return Self.formatMilliseconds(envelope.attackMs)
        case .release: return Self.formatMilliseconds(envelope.releaseMs)
        case .hold: return Self.formatMilliseconds(envelope.holdMs)
        case .decay: return Self.formatMilliseconds(envelope.decayMs)
        case .sustain:
            return envelope.sustainDb <= -60 ? "−∞ dB" : String(format: "%.1f dB", envelope.sustainDb)
        }
    }

    func setEnvelopeValue(
        _ parameter: EnvelopeParameter,
        moduleIndex: Int,
        normalized rawValue: Double
    ) {
        guard moduleIndex != 6, moduleEnvelopes.indices.contains(moduleIndex), rawValue.isFinite else { return }
        let normalized = min(1, max(0, rawValue))
        var envelope = moduleEnvelopes[moduleIndex]
        switch parameter {
        case .attack: envelope.attackMs = normalized * 15_000
        case .release: envelope.releaseMs = normalized * 25_000
        case .hold: envelope.holdMs = normalized * 15_000
        case .decay: envelope.decayMs = normalized * 25_000
        case .sustain: envelope.sustainDb = -60 + normalized * 60
        }
        guard engine.configureModuleEnvelope(
            moduleIndex,
            attackMs: Float(envelope.attackMs),
            holdMs: Float(envelope.holdMs),
            decayMs: Float(envelope.decayMs),
            releaseMs: Float(envelope.releaseMs),
            glideMs: Float(modulePerformance[moduleIndex].glideTime(bpm: tempo)),
            sustainDb: Float(envelope.sustainDb)
        ) else {
            controlError = "Não foi possível ajustar o envelope."
            return
        }
        if moduleIndex == 7 { synth.apply(envelope); if !isApplyingSnapshot { workspace.storeActiveSynth(synth) } }
        moduleEnvelopes[moduleIndex] = envelope
    }

    func setTempo(_ value: Double) {
        guard value.isFinite, !loadingLoop else { return }
        tempo = min(300, max(60, value))
        _ = engine.setTempo(Float(tempo))
        refreshPulseClock()
        if let selectedLoop, selectedLoop.isLoop {
            _ = engine.controlTrackId(selectedLoop.id, action: "rate", seconds: 0,
                                      loop: true, playbackRate: tempo / 120, syncMetronome: false)
        }
        applyMetronome(restart: false)
    }

    func setEqualizer(_ equalizer: BronzeEqualizer, moduleIndex: Int) {
        guard moduleEqualizers.indices.contains(moduleIndex), !isApplyingSnapshot else { return }
        do { try equalizer.validate() } catch { return }
        guard Self.sendEqualizer(equalizer, moduleIndex: moduleIndex, engine: engine) else {
            controlError = "Não foi possível ajustar o equalizador."
            return
        }
        moduleEqualizers[moduleIndex] = equalizer
    }

    func editEQBand(_ index: Int, moduleIndex: Int, edit: (inout BronzeEQBand) -> Void) {
        guard moduleEqualizers.indices.contains(moduleIndex), (0..<5).contains(index) else { return }
        var eq = moduleEqualizers[moduleIndex]
        edit(&eq.bands[index])
        setEqualizer(eq, moduleIndex: moduleIndex)
    }

    nonisolated private static func sendEqualizer(_ eq: BronzeEqualizer, moduleIndex: Int,
                                                  engine: HookKeysNativeEngine) -> Bool {
        engine.configureEqualizer(moduleIndex, enabled: eq.enabled,
            types: eq.bands.map { NSNumber(value: $0.type) },
            frequencies: eq.bands.map { NSNumber(value: $0.frequency) },
            gains: eq.bands.map { NSNumber(value: $0.gain) },
            qualities: eq.bands.map { NSNumber(value: $0.quality) },
            cutStages: eq.bands.map { NSNumber(value: $0.cutStages) })
    }

    func toggleMetronome() {
        guard !loopPlaylistSelected, !(loopPlaying && selectedLoop?.isLoop == true) else { return }
        metronomeEnabled.toggle()
        applyMetronome(restart: metronomeEnabled && !loopPlaying)
    }

    func setReverb(_ reverb: BronzeReverb, moduleIndex: Int) {
        guard moduleReverbs.indices.contains(moduleIndex), !isApplyingSnapshot, engineState == .ready else { return }
        do { try reverb.validate() } catch { return }
        guard moduleReverbs[moduleIndex] != reverb else { return }
        moduleReverbs[moduleIndex] = reverb
        // Only the newest drag value waits behind an IR preparation. No long
        // FIFO of obsolete Mix positions and no convolution allocation on main.
        pendingReverbs[moduleIndex] = reverb
        if !updatingReverb { sendNextReverb() }
    }

    private func sendNextReverb() {
        guard let index = pendingReverbs.keys.min(), let next = pendingReverbs.removeValue(forKey: index) else {
            BronzeInteraction.write { updatingReverb = false }
            scheduleSessionSave()
            return
        }
        BronzeInteraction.write { updatingReverb = true }
        let engine = self.engine
        audioQueue.async { [weak self] in
            let success = engine.configureReverb(index, enabled: next.enabled, impulse: next.impulse,
                mix: Float(next.mix), decay: Float(next.decay), lowCut: Float(next.lowCut), mod: Float(next.mod))
            DispatchQueue.main.async {
                guard let self else { return }
                if success {
                    self.committedReverbs[index] = next
                } else if self.pendingReverbs[index] == nil {
                    self.moduleReverbs[index] = self.committedReverbs[index]
                    self.controlError = "Não foi possível preparar o reverb. O ajuste anterior foi mantido."
                }
                self.sendNextReverb()
            }
        }
    }

    func setDelay(_ delay: BronzeDelay, moduleIndex: Int) {
        guard moduleDelays.indices.contains(moduleIndex), !isApplyingSnapshot, engineState == .ready else { return }
        do { try delay.validate() } catch { return }
        guard moduleDelays[moduleIndex] != delay else { return }
        moduleDelays[moduleIndex] = delay
        pendingDelays[moduleIndex] = delay
        if !updatingDelay { sendNextDelay() }
    }

    private func sendNextDelay() {
        guard let index = pendingDelays.keys.min(), let next = pendingDelays.removeValue(forKey: index) else {
            BronzeInteraction.write { updatingDelay = false }
            scheduleSessionSave()
            return
        }
        BronzeInteraction.write { updatingDelay = true }
        let engine = self.engine
        audioQueue.async { [weak self] in
            let success = Self.sendDelay(next, moduleIndex: index, engine: engine)
            DispatchQueue.main.async {
                guard let self else { return }
                if success {
                    self.committedDelays[index] = next
                } else if self.pendingDelays[index] == nil {
                    self.moduleDelays[index] = self.committedDelays[index]
                    self.controlError = "Não foi possível preparar o Delay. O ajuste anterior foi mantido."
                }
                self.sendNextDelay()
            }
        }
    }

    nonisolated private static func sendDelay(_ delay: BronzeDelay, moduleIndex: Int, engine: HookKeysNativeEngine) -> Bool {
        engine.configureDelay(moduleIndex, enabled: delay.enabled, sync: delay.sync,
            milliseconds: Float(delay.milliseconds), beatMultiplier: Float(delay.beatMultiplier),
            feedback: Float(delay.feedback), mix: Float(delay.mix))
    }

    func setSoundEffects(_ effects: BronzeSoundEffects, moduleIndex: Int) {
        guard moduleSoundEffects.indices.contains(moduleIndex), !isApplyingSnapshot, engineState == .ready else { return }
        do { try effects.validate(moduleIndex: moduleIndex) } catch { return }
        guard moduleSoundEffects[moduleIndex] != effects else { return }
        moduleSoundEffects[moduleIndex] = effects
        pendingSoundEffects[moduleIndex] = effects
        if !updatingSoundEffects { sendNextSoundEffects() }
    }

    private func sendNextSoundEffects() {
        guard let index = pendingSoundEffects.keys.min(), let next = pendingSoundEffects.removeValue(forKey: index) else {
            BronzeInteraction.write { updatingSoundEffects = false }
            scheduleSessionSave()
            return
        }
        BronzeInteraction.write { updatingSoundEffects = true }
        let engine = self.engine
        audioQueue.async { [weak self] in
            let success = Self.sendSoundEffects(next, moduleIndex: index, engine: engine)
            DispatchQueue.main.async {
                guard let self else { return }
                if success { self.committedSoundEffects[index] = next }
                else if self.pendingSoundEffects[index] == nil {
                    self.moduleSoundEffects[index] = self.committedSoundEffects[index]
                    self.controlError = "Não foi possível ajustar o efeito. O ajuste anterior foi mantido."
                }
                self.sendNextSoundEffects()
            }
        }
    }

    nonisolated private static func sendSoundEffects(_ effects: BronzeSoundEffects, moduleIndex: Int,
                                                     engine: HookKeysNativeEngine) -> Bool {
        engine.configureSoundEffects(moduleIndex,
            compressorEnabled: effects.compressor.enabled, compressor: effects.compressor.values.map { NSNumber(value: $0) },
            chorusEnabled: effects.chorus.enabled, chorus: effects.chorus.values.map { NSNumber(value: $0) },
            vibesEnabled: effects.vibes.enabled, vibes: effects.vibes.values.map { NSNumber(value: $0) },
            vinylEnabled: effects.vibes.vinylEnabled) &&
        engine.configureStompEffects(moduleIndex,
            wahEnabled: effects.wah.enabled, wah: effects.wah.values.map { NSNumber(value: $0) },
            phaserEnabled: effects.phaser.enabled, phaser: effects.phaser.values.map { NSNumber(value: $0) },
            ampEnabled: effects.amp.enabled, amp: effects.amp.values.map { NSNumber(value: $0) })
    }

    @discardableResult
    func setSynth(_ next: BronzeSynth) -> Bool {
        guard engineState == .ready, !isApplyingSnapshot else { return false }
        do { try next.validate() } catch { return false }
        guard Self.sendSynth(next, engine: engine) else {
            controlError = "Não foi possível ajustar o synth."
            return false
        }
        synth = next
        workspace.storeActiveSynth(next)
        moduleEnvelopes[7] = next.envelope
        scheduleSessionSave()
        return true
    }

    nonisolated private static func sendSynth(_ sound: BronzeSynth, engine: HookKeysNativeEngine) -> Bool {
        engine.configureCatSynth(sound.catPatch.map { NSNumber(value: $0) }, holdMs: Float(sound.holdMs), options: sound.engineOptions)
    }

    func selectMetronomeClick(_ sound: Int) {
        metronomeClickSound = min(5, max(1, sound))
        applyMetronome(restart: false)
    }

    func setMetronomeOptions(accent: Bool, doubleTime: Bool) {
        metronomeAccent = accent
        metronomeDoubleTime = doubleTime
        applyMetronome(restart: false)
    }

    func setTimeSignature(numerator: Int, denominator: Int) {
        timeSignatureNumerator = min(16, max(1, numerator))
        timeSignatureDenominator = (1...16).contains(denominator) ? denominator : 4
        refreshPulseClock()
        applyMetronome(restart: metronomeEnabled && !loopPlaying)
    }

    func setPulse(_ pulse: BronzePulse, moduleIndex: Int) {
        guard modulePulses.indices.contains(moduleIndex), !isApplyingSnapshot, engineState == .ready else { return }
        do { try pulse.validate() } catch { return }
        guard Self.sendPulse(pulse, moduleIndex: moduleIndex, tempo: tempo,
            numerator: timeSignatureNumerator, denominator: timeSignatureDenominator, engine: engine) else {
            controlError = "Não foi possível ajustar o Pulse."
            return
        }
        modulePulses[moduleIndex] = pulse
    }

    private func refreshPulseClock() {
        for index in BronzePlayerLayout.normalModuleIDs where modulePerformance[index].glideSync {
            if !Self.sendPerformanceGlide(modulePerformance[index], envelope: moduleEnvelopes[index],
                moduleIndex: index, tempo: tempo, engine: engine) { controlError = "Não foi possível sincronizar o Glide." }
        }
        for index in moduleArpeggiators.indices where moduleArpeggiators[index].enabled {
            if !Self.sendArpeggiator(moduleArpeggiators[index], moduleIndex: index, tempo: tempo,
                numerator: timeSignatureNumerator, denominator: timeSignatureDenominator, engine: engine) {
                controlError = "Não foi possível sincronizar o Arpeggiator."
            }
        }
        for index in modulePulses.indices where modulePulses[index].enabled {
            if !Self.sendPulse(modulePulses[index], moduleIndex: index, tempo: tempo,
                numerator: timeSignatureNumerator, denominator: timeSignatureDenominator, engine: engine) {
                controlError = "Não foi possível sincronizar o Pulse. Tente novamente."
            }
        }
    }

    nonisolated private static func sendPulse(_ pulse: BronzePulse, moduleIndex: Int, tempo: Double,
        numerator: Int, denominator: Int, engine: HookKeysNativeEngine) -> Bool {
        engine.configureTranceGate(moduleIndex, enabled: pulse.enabled, steps: pulse.steps, length: pulse.length,
            beatMultiplier: Float(pulse.beatMultiplier(bpm: tempo)),
            measureBeats: Float(pulse.measureBeats(numerator: numerator, denominator: denominator)),
            gate: Float(pulse.gate), depth: Float(pulse.depth), attackMs: Float(pulse.attack),
            releaseMs: Float(pulse.release), swing: Float(pulse.swing))
    }

    func setArpeggiator(_ arp: BronzeArpeggiator, moduleIndex: Int) {
        guard moduleArpeggiators.indices.contains(moduleIndex), moduleIndex != 6,
              engineState == .ready, !isApplyingSnapshot else { return }
        do { try arp.validate(moduleIndex: moduleIndex) } catch { return }
        guard Self.sendArpeggiator(arp, moduleIndex: moduleIndex, tempo: tempo,
            numerator: timeSignatureNumerator, denominator: timeSignatureDenominator, engine: engine) else {
            controlError = "Não foi possível ajustar o Arpeggiator."
            return
        }
        moduleArpeggiators[moduleIndex] = arp
    }

    /// Velocity Global: a curva que todos os módulos em Global usam.
    var globalVelocity: BronzeGlobalVelocityCurve { workspace.globalVelocity ?? BronzeGlobalVelocityCurve() }

    /// Muda a curva Global e leva a mudança a todos os módulos que estão em Global.
    func setGlobalVelocity(_ value: BronzeGlobalVelocityCurve) {
        guard engineState == .ready, !isApplyingSnapshot, (try? value.validate()) != nil else { return }
        workspace.globalVelocity = value
        for index in modulePerformance.indices where modulePerformance[index].velocityMode == BronzeModulePerformance.globalVelocityMode {
            setPerformance(modulePerformance[index].resolvingGlobalVelocity(value), moduleIndex: index)
        }
    }

    func setPerformance(_ value: BronzeModulePerformance, moduleIndex: Int) {
        guard modulePerformance.indices.contains(moduleIndex), engineState == .ready, !isApplyingSnapshot else { return }
        var value = value
        if value.usesDefaultOutput {
            value.outputUsesDefault = true
            value.outputStart = mixer.channelStart(4); value.outputCount = mixer.channelCount(4)
        }
        if BronzePlayerLayout.isSampleModule(moduleIndex) {
            if value.mode != modulePerformance[moduleIndex].mode { value.portamento = value.mode == 1 }
            else if value.portamento != modulePerformance[moduleIndex].portamento { value.mode = value.portamento ? 1 : 0 }
        }
        do { try value.validate() } catch { return }
        refreshPedalNoiseFonts()
        guard Self.sendPerformance(value, moduleIndex: moduleIndex,
                fontKey: soundFont(forModule: moduleIndex)?.id, engine: engine),
              Self.sendPerformanceGlide(value, envelope: moduleEnvelopes[moduleIndex], moduleIndex: moduleIndex,
                tempo: tempo, engine: engine) else {
            controlError = "Não foi possível ajustar a configuração do módulo."
            return
        }
        modulePerformance[moduleIndex] = value
        if moduleIndex == 6 {
            _ = engine.configureModuleModulation(6, mode: value.modulationMode,
                rateHz: Float(value.modulationRate), intensity: Float(value.modulationIntensity))
        }
    }

    nonisolated private static func sendPerformance(_ value: BronzeModulePerformance,
        moduleIndex: Int, fontKey: String?, engine: HookKeysNativeEngine) -> Bool {
        let pedalNoise = BronzePlayerLayout.isSampleModule(moduleIndex) && BronzePedalNoise.allows(fontKey: fontKey)
        let releaseNoise = BronzeReleaseNoise.module(moduleIndex) && BronzeReleaseNoise.allows(fontKey: fontKey)
        let felt = BronzeReleaseNoise.module(moduleIndex) && BronzeFelt.allows(fontKey: fontKey)
        // Só o módulo Organ (7) usa o modo 1; todos os timbres, inclusive Organ da biblioteca, usam o modo 2.
        let sameKeyMode = moduleIndex == 6 ? BronzeSameKey.organModule : BronzeSameKey.monoOnItself
        guard engine.configurePerformance(moduleIndex, routing: value.routingValues.map { NSNumber(value: $0) },
            velocity: value.engineVelocityValues(pedalNoise: pedalNoise, releaseNoise: releaseNoise, felt: felt, sameKeyMode: sameKeyMode).map { NSNumber(value: $0) }, sustain: value.sustain,
            modulation: value.modulation, noSens: value.velocityDepth == 0, dualMono: value.dualMono) else { return false }
        guard engine.configureModulePitch(moduleIndex, tuning: Float(value.tuningValue), transpose: value.transposeValue,
            lowCutHz: Float(value.lowCut)) else { return false }
        if moduleIndex == 6 || moduleIndex == 7 { return true }
        return engine.configureModuleModulation(moduleIndex, mode: value.modulationMode,
            rateHz: Float(value.modulationRate), intensity: Float(value.modulationIntensity))
    }

    nonisolated private static func sendPerformanceGlide(_ value: BronzeModulePerformance, envelope: BronzeEnvelope,
        moduleIndex: Int, tempo: Double, engine: HookKeysNativeEngine) -> Bool {
        if moduleIndex == 6 || moduleIndex == 7 { return true }
        guard engine.configureGlide(moduleIndex, portamento: value.portamento,
            velocityGateEnabled: value.glideVelocityGate, velocityGateInverted: value.glideVelocityInverted,
            velocityThreshold: value.glideVelocityThreshold) else { return false }
        return engine.configureModuleEnvelope(moduleIndex, attackMs: Float(envelope.attackMs), holdMs: Float(envelope.holdMs),
            decayMs: Float(envelope.decayMs), releaseMs: Float(envelope.releaseMs),
            glideMs: Float(value.glideTime(bpm: tempo)), sustainDb: Float(envelope.sustainDb))
    }

    func setTone(_ value: BronzeTone, moduleIndex: Int) {
        guard moduleTones.indices.contains(moduleIndex), engineState == .ready, !isApplyingSnapshot else { return }
        do { try value.validate(moduleIndex: moduleIndex) } catch { return }
        guard Self.sendTone(value, moduleIndex: moduleIndex, engine: engine) else {
            controlError = "Não foi possível ajustar o filtro/Gain."
            return
        }
        moduleTones[moduleIndex] = value
    }

    nonisolated private static func sendTone(_ value: BronzeTone, moduleIndex: Int, engine: HookKeysNativeEngine) -> Bool {
        // Bronze B3 sem o Gain interno: vai sempre 0 dB, mesmo de sessões antigas.
        var values = value.values
        if !BronzeToneParameter.moduleHasGain(moduleIndex), values.indices.contains(BronzeToneParameter.gain.index) {
            values[BronzeToneParameter.gain.index] = 0
        }
        return engine.configureTone(moduleIndex, enabled: moduleIndex != 6 && (value.enabled || value[.cutoff] < 20000 || value.envelopeEnabled || value.velocityEnabled == true), type: value.type,
            values: values.map { NSNumber(value: $0) }, velocity: (value.engineVelocity + (value.velocityInputs ?? BronzeVelocityInputs.grid)).map { NSNumber(value: $0) },
            envelopeEnabled: value.envelopeEnabled) &&
        engine.configureGainLimiter(moduleIndex, enabled: moduleIndex != 6)
    }

    nonisolated private static func sendArpeggiator(_ arp: BronzeArpeggiator, moduleIndex: Int, tempo: Double,
        numerator: Int, denominator: Int, engine: HookKeysNativeEngine) -> Bool {
        engine.configureArpeggiator(moduleIndex, enabled: arp.enabled, mode: arp.mode, octaves: arp.octaves,
            beatMultiplier: Float(arp.beatMultiplier(bpm: tempo)),
            measureBeats: arp.sync ? Float(arp.measureBeats(numerator: numerator, denominator: denominator)) : 0,
            gate: Float(arp.gate), swing: Float(arp.swing), autoFaderEnabled: arp.enabled && arp.autoFaderEnabled,
            autoFaderBeats: Float(arp.autoFaderBeats(numerator: numerator, denominator: denominator)),
            autoFaderDepthDb: Float(arp.autoFaderDepthDb))
    }

    func selectLoop(_ loop: BundledLoop, autoplay: Bool = false) {
        guard !loadingLoop, engineState == .ready else { return }
        guard selectedLoop?.id != loop.id || selectedLoop?.mediaKey != loop.mediaKey ||
              selectedLoop?.playlistID != loop.playlistID || selectedLoop?.isLoop != loop.isLoop else { return }
        let mediaURL = loop.mediaKey.flatMap { try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()).url($0) }
        guard let url = mediaURL ?? Bundle.main.url(forResource: loop.fileName, withExtension: "mp3",
                                        subdirectory: "loops") else {
            controlError = "O arquivo de \(loop.name) não foi encontrado no app."
            return
        }
        let previousID = selectedLoop?.id
        loadingLoop = true
        let engine = self.engine
        let cachedDuration = loop.mediaKey == nil ? loopDurations[loop.id] : nil
        audioQueue.async { [weak self] in
            let duration = cachedDuration ?? engine.loadTrackId(loop.id, path: url.path)
            if duration > 0, let previousID {
                _ = engine.controlTrackId(previousID, action: "pause", seconds: 0,
                                          loop: true, playbackRate: 1, syncMetronome: false)
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.loadingLoop = false
                guard duration > 0 else {
                    self.controlError = "Não foi possível carregar \(loop.name)."
                    return
                }
                if loop.mediaKey == nil { self.loopDurations[loop.id] = duration }
                self.selectedLoop = loop
                self.applyLoopChannelMode()
                self.loopDuration = duration
                self.loopPosition = 0
                self.loopPlaying = false
                if loop.isLoop { self.setTimeSignature(numerator: loop.numerator, denominator: loop.denominator) }
                self.applyMetronome(restart: false)
                if autoplay { self.toggleLoopPlayback() }
            }
        }
    }

    func seekLoop(to seconds: Double) {
        guard let selectedLoop, !loadingLoop, !loopPlaying, seconds.isFinite else { return }
        let position = min(loopDuration, max(0, seconds))
        if engine.controlTrackId(selectedLoop.id, action: "seek", seconds: position,
            loop: true, playbackRate: 1, syncMetronome: false) { loopPosition = position }
    }

    func toggleLoopPlayback() {
        guard let selectedLoop, !loadingLoop else { return }
        if loopPlaying {
            guard engine.controlTrackId(selectedLoop.id, action: "pause", seconds: 0,
                                        loop: true, playbackRate: 1, syncMetronome: false) else { return }
            loopPlaying = false
            loopPosition = 0
            applyMetronome(restart: false)
            return
        }
        // O click dos loops vem do arquivo, sem sincronizar o metrônomo.
        applyLoopChannelMode()
        let id = selectedLoop.id
        let shouldRepeat = selectedLoop.isLoop || (workspace.playlistSidebar?.scope == "all" ? playlistSidebar.repeatEnabled : workspace.playlists.first(where: { $0.id == selectedLoop.playlistID })?.repeatEnabled == true)
        guard engine.controlTrackId(id, action: "loop", seconds: 0, loop: shouldRepeat,
                                    playbackRate: 1, syncMetronome: false),
              engine.controlTrackId(id, action: "rate", seconds: 0, loop: true,
                                    playbackRate: selectedLoop.isLoop ? tempo / 120 : 1, syncMetronome: false),
              engine.controlTrackId(id, action: "seek", seconds: loopPosition, loop: true,
                                    playbackRate: 1, syncMetronome: false) else {
            controlError = "Não foi possível preparar o loop."
            return
        }
        loopPlaying = true
        applyMetronome(restart: false)
        guard engine.controlTrackId(id, action: "play", seconds: 0, loop: true,
                                    playbackRate: selectedLoop.isLoop ? tempo / 120 : 1, syncMetronome: false) else {
            loopPlaying = false
            applyMetronome(restart: false)
            controlError = "Não foi possível iniciar o loop."
            return
        }
    }

    private func refreshLoopPosition() {
        guard loopPlaying, !loadingLoop, !trackStatusPending, let id = selectedLoop?.id else { return }
        trackStatusPending = true
        let engine = self.engine
        audioQueue.async { [weak self] in
            let status = engine.trackStatus()
            let sourceID = (status["activeId"] as? NSNumber)?.intValue
            let position = (status["positionSeconds"] as? NSNumber)?.doubleValue ?? 0
            let ended = (status["ended"] as? NSNumber)?.boolValue ?? false
            DispatchQueue.main.async {
                guard let self else { return }
                self.trackStatusPending = false
                if self.loopPlaying && self.selectedLoop?.id == id && sourceID == id {
                    self.loopPosition = position
                    if ended {
                        // Música terminou: a barra de progresso volta ao começo.
                        self.loopPosition = 0
                        self.loopPlaying = false
                        self.applyMetronome(restart: false)
                        self.advanceUserTrack()
                    }
                }
            }
        }
    }

    // Pitch e Mod mudam muitas vezes por segundo: só as rodas redesenham.
    private(set) var keyboardPitch = 0.5 { didSet { livePitch.update(keyboardPitch) } }
    private(set) var keyboardModulation = 0.0 { didSet { liveModulation.update(keyboardModulation) } }
    let livePitch = BronzeLiveValue(0.5)
    let liveModulation = BronzeLiveValue(0.0)

    private func receiveMIDIBatch(_ batch: [BronzeMIDIInbox.Event]) {
        for event in batch {
            switch event {
            case let .control(slot, device, channel, cc, value):
                if cc == 64 { receiveChordPedal(slot: slot, value: value) }
                if cc == 1 { showControllerModulation(slot: slot, value: value) }
                receiveControl(slot: slot, device: device, channel: channel, cc: cc, value: value)
                receiveDrummerControl(channel: channel, cc: cc, value: value)
            case let .pitch(slot, value):
                showControllerPitch(slot: slot, value: value)
            }
        }
    }

    private var keyboardInputSlot: Int {
        midiDevices.isEmpty ? 3 : min(2, max(0, UserDefaults.standard.integer(forKey: "bronze.keyboardMidiSlot") - 1))
    }

    func selectKeyboardMidiSlot(_ slot: Int) {
        stopPerformanceNotes()
        setKeyboardPitch(0.5)
        setKeyboardModulation(0)
        UserDefaults.standard.set(min(3, max(1, slot)), forKey: "bronze.keyboardMidiSlot")
        publishMIDIKeyboard()
    }

    // As rodas Pitch e Mod do teclado na tela acompanham o primeiro dispositivo
    // MIDI (MIDI 1). Só a tela muda: o motor já recebeu a mensagem do controlador.
    private func showControllerPitch(slot: Int, value: Int) {
        guard slot == 0 else { return }
        let normalized = min(1, max(0, Double(value) / 16383))
        if abs(normalized - keyboardPitch) > 0.0005 { keyboardPitch = normalized }
    }

    private func showControllerModulation(slot: Int, value: Int) {
        guard slot == 0 else { return }
        let normalized = min(1, max(0, Double(value) / 127))
        if normalized != keyboardModulation { keyboardModulation = normalized }
    }

    func setKeyboardPitch(_ normalized: Double) {
        guard normalized.isFinite else { return }
        keyboardPitch = min(1, max(0, normalized))
        let route = keyboardPitchRoute ?? keyboardInputSlot
        let value = Int((keyboardPitch * 16383).rounded())
        _ = engine.sendMidi(fromSlot: route, status: 0xE0, data1: value & 0x7F, data2: (value >> 7) & 0x7F, timestamp: 0)
        keyboardPitchRoute = keyboardPitch == 0.5 ? nil : route
    }

    func setKeyboardModulation(_ normalized: Double) {
        guard normalized.isFinite else { return }
        keyboardModulation = min(1, max(0, normalized))
        let route = keyboardInputSlot
        if let previous = keyboardModulationRoute, previous != route {
            if engine.sendMidi(fromSlot: previous, status: 0xB0, data1: 1, data2: 0, timestamp: 0) {
                receiveOrganModulation(0, from: previous)
            }
        }
        let value = Int((keyboardModulation * 127).rounded())
        if engine.sendMidi(fromSlot: route, status: 0xB0, data1: 1, data2: value, timestamp: 0) {
            receiveOrganModulation(value, from: route)
        }
        keyboardModulationRoute = keyboardModulation == 0 ? nil : route
    }

    private func publishMIDIKeyboard() {
        let selected = UserDefaults.standard.stringArray(forKey: "bronze.midiDevices") ?? Array(midiDevices.prefix(3).map(\.id))
        let slot = keyboardInputSlot
        let device = selected.indices.contains(slot) ? selected[slot] : ""
        let notes = midiKeyboard.notes(forDevice: device)
        midiKeyboardNotes.update(notes)
    }

    func setKeyboardNote(_ note: Int, pressed: Bool, velocity: Int) {
        guard (0...127).contains(note) else { return }
        if pressed {
            acceptRangeNote(note)
            guard heldKeyboardNotes.insert(note).inserted else { return }
            let route = keyboardInputSlot
            keyboardNoteRoutes[note] = route
            _ = engine.sendMidi(fromSlot: route, status: 0x90, data1: note, data2: min(127, max(1, velocity)), timestamp: 0)
        } else {
            guard heldKeyboardNotes.remove(note) != nil else { return }
            let route = keyboardNoteRoutes.removeValue(forKey: note) ?? keyboardInputSlot
            _ = engine.sendMidi(fromSlot: route, status: 0x80, data1: note, data2: 0, timestamp: 0)
        }
    }

    func stopPerformanceNotes() {
        for note in heldKeyboardNotes {
            _ = engine.sendMidi(fromSlot: keyboardNoteRoutes[note] ?? keyboardInputSlot, status: 0x80, data1: note, data2: 0, timestamp: 0)
        }
        heldKeyboardNotes.removeAll()
        keyboardNoteRoutes.removeAll()
        for (key, slot) in organScreenNotes {
            _ = engine.sendMidi(fromSlot: slot, status: 0x80, data1: key % 128, data2: 0, timestamp: 0)
        }
        organScreenNotes.removeAll()
    }

    /// Manuais do B3 na tela: cada um toca como o dispositivo dele (Map Keyboard).
    private var organScreenNotes: [Int: Int] = [:]
    func setOrganManualNote(lower: Bool, note: Int, pressed: Bool, velocity: Int) {
        guard (0...127).contains(note) else { return }
        let key = (lower ? 128 : 0) + note
        if pressed {
            acceptRangeNote(note)
            guard organScreenNotes[key] == nil else { return }
            let slot = organManualSlot(lower: lower)
            organScreenNotes[key] = slot
            _ = engine.sendMidi(fromSlot: slot, status: 0x90, data1: note, data2: min(127, max(1, velocity)), timestamp: 0)
        } else if let slot = organScreenNotes.removeValue(forKey: key) {
            _ = engine.sendMidi(fromSlot: slot, status: 0x80, data1: note, data2: 0, timestamp: 0)
        }
    }

    func prepareForBackground() {
        setKeyboardPitch(0.5)
        saveSessionNow()
        stopPerformanceNotes()
        // Only release screen touches. Continuous pads and one-shot FX keep
        // rendering through the playback audio session while the app is hidden.
        endEffectTouches()
    }

    func togglePad(_ index: Int) {
        guard (0..<12).contains(index), engineState == .ready else { return }
        let stopping = activePad == index && activePadBank == selectedPadBank
        if let previous = activePad {
            guard engine.setPadNote(60 + previous, bankIndex: activePadBank, enabled: false, velocity: 127) else {
                controlError = "Não foi possível liberar o pad anterior."
                return
            }
        }
        activePad = nil
        guard !stopping else { return }
        guard engine.setPadNote(60 + index, bankIndex: selectedPadBank, enabled: true, velocity: 127) else {
            controlError = "Não foi possível iniciar o pad."
            return
        }
        activePadBank = selectedPadBank
        activePad = index
    }

    func selectPadBank(_ bank: Int) {
        guard (0..<2).contains(bank) else { return }
        selectedPadBank = bank
    }

    func isPadActive(_ index: Int) -> Bool {
        activePad == index && activePadBank == selectedPadBank
    }

    func padFilterText(_ normalized: Double) -> String {
        let hz = 20 * pow(1000, normalized)
        return hz >= 1000 ? String(format: "%.1f kHz", hz / 1000) : String(format: "%.0f Hz", hz)
    }

    func setPadFilter(low: Bool, normalized: Double) {
        guard normalized.isFinite else { return }
        let value = min(1, max(0, normalized))
        let nextLow = low ? value : padFilterLow
        let nextHigh = low ? padFilterHigh : value
        guard engine.setPadOutputGainDb(outputDb(1), enabled: mixer.enabled[1], channelStart: mixer.channelStart(1), channelCount: mixer.channelCount(1),
            lowCutHz: Float(20 * pow(1000, nextLow)), highCutHz: Float(20 * pow(1000, nextHigh))) else {
            controlError = "Não foi possível ajustar o filtro dos pads."
            return
        }
        padFilterLow = nextLow
        padFilterHigh = nextHigh
    }

    var selectedUserPlaylist: BronzeUserPlaylist? { workspace.playlist(workspace.selectedPlaylist) }

    var loopPlaylistSelected: Bool {
        if let scope = workspace.playlistSidebar?.scope {
            return scope == "bundled" || workspace.playlists.first(where: { $0.id.uuidString == scope })?.isLoop == true
        }
        return selectedUserPlaylist?.isLoop == true
    }

    func setLoopClickEnabled(_ enabled: Bool) {
        loopClickEnabled = enabled
        applyLoopChannelMode()
    }

    private func applyLoopChannelMode() {
        guard let track = selectedLoop else { return }
        _ = engine.controlTrackId(track.id, action: "right-mono", seconds: 0,
            loop: track.isLoop && !loopClickEnabled, playbackRate: 1, syncMetronome: false)
    }

    var playlistSidebar: BronzePlaylistSidebarSettings { workspace.playlistSidebar ?? BronzePlaylistSidebarSettings() }

    func editPlaylistSidebar(_ change: (inout BronzePlaylistSidebarSettings) -> Void) {
        var next = playlistSidebar
        change(&next)
        guard (try? next.validate()) != nil else { return }
        workspace.playlistSidebar = next
        applyMetronome(restart: false)
        if let track = selectedLoop, !track.isLoop {
            let repeatTrack = next.scope == "all" ? next.repeatEnabled : workspace.playlists.first(where: { $0.id == track.playlistID })?.repeatEnabled == true
            _ = engine.controlTrackId(track.id, action: "loop", seconds: 0, loop: repeatTrack, playbackRate: 1, syncMetronome: false)
        }
    }

    var allSidebarTracks: [(playlist: BronzeUserPlaylist, track: BronzeUserTrack)] {
        let library = workspace.playlist(BronzeUserWorkspace.libraryPlaylistID)!
        let tracks = library.tracks.map { (playlist: library, track: $0) }
        let order = playlistSidebar.order["all"] ?? []
        let ranks = Dictionary(uniqueKeysWithValues: order.enumerated().map { ($0.element, $0.offset) })
        return tracks.enumerated().sorted {
            (ranks[$0.element.track.id.uuidString] ?? (order.count + $0.offset)) < (ranks[$1.element.track.id.uuidString] ?? (order.count + $1.offset))
        }.map(\.element)
    }

    func selectPlaylist(_ id: UUID?, preserveSidebarScope: Bool = false) {
        guard !loadingLoop, !importingMedia else { return }
        workspace.selectedPlaylist = id
        workspace.selectedTrack = nil
        if !preserveSidebarScope {
            var sidebar = playlistSidebar
            sidebar.scope = id == BronzeUserWorkspace.libraryPlaylistID ? "all" : id?.uuidString ?? "bundled"
            workspace.playlistSidebar = sidebar
        }
        applyMetronome(restart: false)
    }

    func createPlaylist(name: String, loop: Bool) {
        guard workspace.playlists.count < 256 else { return }
        let list = BronzeUserPlaylist(name: BronzeUserWorkspace.name(name, fallback: loop ? "Playlist de loop" : "Normal Playlist"), isLoop: loop)
        workspace.playlists.append(list)
        selectPlaylist(list.id)
    }

    func editPlaylist(_ next: BronzeUserPlaylist) {
        var next = next
        // Loops: o repeat fica sempre ligado.
        if next.id == BronzeUserWorkspace.loopsPlaylistID { next.repeatEnabled = true; next.autoAdvance = false; next.isLoop = false }
        guard let index = workspace.playlists.firstIndex(where: { $0.id == next.id }), !importingMedia else { return }
        var edited = workspace
        edited.playlists[index] = next
        guard (try? edited.validate()) != nil else { return }
        workspace = edited
        applyMetronome(restart: false)
        if selectedLoop?.playlistID == next.id, let track = selectedLoop {
            _ = engine.controlTrackId(track.id, action: "loop", seconds: 0, loop: next.isLoop || next.repeatEnabled,
                playbackRate: 1, syncMetronome: false)
        }
    }

    func savePlaylist(_ id: UUID?, name: String, loop: Bool, trackIDs: Set<UUID>) {
        guard !importingMedia, !loadingLoop, id != BronzeUserWorkspace.libraryPlaylistID,
              !BronzeUserWorkspace.isFixed(id) else { return }
        let library = workspace.allLibraryTracks
        let old = workspace.playlist(id)
        var next = old ?? BronzeUserPlaylist(name: "Playlist")
        next.name = BronzeUserWorkspace.name(String(name.prefix(40)), fallback: "Playlist")
        next.isLoop = loop
        if loop { next.repeatEnabled = false; next.autoAdvance = false }
        let selected = library.filter { trackIDs.contains($0.id) }
        let selectedKeys = Set(selected.map(\.key))
        next.tracks = (old?.tracks ?? []).filter { selectedKeys.contains($0.key) }
        let retained = Set(next.tracks.map(\.key))
        next.tracks += selected.filter { !retained.contains($0.key) }.map { BronzeUserTrack(name: $0.name, key: $0.key) }
        guard next.tracks.count <= 2000 else { controlError = "Limite de 2000 músicas por playlist."; return }
        workspace.libraryTracks = library
        var candidate = workspace
        if let position = candidate.playlists.firstIndex(where: { $0.id == next.id }) { candidate.playlists[position] = next }
        else { candidate.playlists.append(next) }
        candidate.selectedPlaylist = next.id; candidate.selectedTrack = nil
        guard (try? candidate.validate()) != nil else { return }
        workspace = candidate
        if selectedLoop?.playlistID == next.id && !next.tracks.contains(where: { $0.id == selectedLoop?.trackID }) { stopSelectedTrack() }
        editPlaylist(next)
        selectPlaylist(next.id)
    }

    func removeLibraryTrack(_ id: UUID) {
        guard !importingMedia, !loadingLoop, let track = workspace.allLibraryTracks.first(where: { $0.id == id }) else { return }
        workspace.libraryTracks = workspace.allLibraryTracks.filter { $0.key != track.key }
        if selectedLoop?.mediaKey == track.key { stopSelectedTrack() }
        for index in workspace.playlists.indices { workspace.playlists[index].tracks.removeAll { $0.key == track.key } }
        if let selected = workspace.selectedTrack, workspace.playlist(workspace.selectedPlaylist)?.tracks.contains(where: { $0.id == selected }) != true { workspace.selectedTrack = nil }
    }

    func deletePlaylist(_ id: UUID) {
        guard !importingMedia, !loadingLoop, !BronzeUserWorkspace.isFixed(id) else { return }
        if selectedLoop?.playlistID == id { stopSelectedTrack() }
        workspace.libraryTracks = workspace.allLibraryTracks
        workspace.playlists.removeAll { $0.id == id }
        if workspace.selectedPlaylist == id { workspace.selectedPlaylist = nil; workspace.selectedTrack = nil }
        // Original documents and private audio files remain recoverable in backup.
    }

    func removeTrack(_ id: UUID, playlistID: UUID) {
        guard let list = workspace.playlists.firstIndex(where: { $0.id == playlistID }), !importingMedia, !loadingLoop else { return }
        if selectedLoop?.trackID == id { stopSelectedTrack() }
        workspace.libraryTracks = workspace.allLibraryTracks
        workspace.playlists[list].tracks.removeAll { $0.id == id }
        if workspace.selectedTrack == id { workspace.selectedTrack = nil }
    }

    // MARK: Loops do R2

    /// Loops sendo baixados (chave no R2).
    @BronzeModelState private(set) var loopDownloads: Set<String> = []

    var loopsPlaylist: BronzeUserPlaylist? { workspace.playlist(BronzeUserWorkspace.loopsPlaylistID) }

    /// Loops do catálogo que ainda não foram baixados, na ordem do R2.
    var pendingCatalogLoops: [BronzeLoopCatalog.Item] {
        let downloaded = Set((loopsPlaylist?.tracks ?? []).map(\.name))
        return BronzeLoopCatalog.items.filter { !downloaded.contains($0.name) }
    }

    func downloadCatalogLoop(_ item: BronzeLoopCatalog.Item) {
        guard account.libraryUnlocked else { controlError = "Desbloqueie a biblioteca para baixar os loops."; return }
        guard persistenceAvailable, !isApplyingSnapshot, !loopDownloads.contains(item.key),
              pendingCatalogLoops.contains(item), let source = BronzeLoopCatalog.url(item) else { return }
        loopDownloads.insert(item.key)
        Task { [weak self] in
            let key = await Self.fetchCatalogLoop(source, item: item)
            guard let self else { return }
            self.loopDownloads.remove(item.key)
            guard let key else { self.controlError = "Não foi possível baixar \"\(item.name)\". Confira a internet e tente de novo."; return }
            self.workspace.ensureLoops()
            guard let index = self.workspace.playlists.firstIndex(where: { $0.id == BronzeUserWorkspace.loopsPlaylistID }),
                  !self.workspace.playlists[index].tracks.contains(where: { $0.name == item.name }) else {
                (try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()))?.discardImport(key)
                return
            }
            self.workspace.playlists[index].tracks.append(BronzeUserTrack(name: BronzeUserWorkspace.name(item.name, fallback: "Loop"), key: key))
            self.saveSessionNow()
        }
    }

    /// Baixa o WAV, confere que é WAV de verdade e guarda nas músicas do app. Devolve a chave.
    nonisolated private static func fetchCatalogLoop(_ source: URL, item: BronzeLoopCatalog.Item) async -> String? {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("bronze-loop-" + UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        do {
            let (temp, response) = try await URLSession.shared.download(from: source)
            defer { try? FileManager.default.removeItem(at: temp) }
            guard (response as? HTTPURLResponse)?.statusCode == 200 else { return nil }
            let handle = try FileHandle(forReadingFrom: temp)
            let header = try handle.read(upToCount: 12) ?? Data()
            try? handle.close()
            guard header.count == 12, header.prefix(4) == Data("RIFF".utf8), header.suffix(4) == Data("WAVE".utf8) else { return nil }
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let file = folder.appendingPathComponent(item.fileName)
            try FileManager.default.moveItem(at: temp, to: file)
            return try BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()).importFile(file)
        } catch { return nil }
    }

    /// Apaga um loop baixado: ele volta para a lista de download.
    func deleteCatalogLoop(_ id: UUID) {
        guard let track = loopsPlaylist?.tracks.first(where: { $0.id == id }), !loadingLoop, !importingMedia else { return }
        removeTrack(id, playlistID: BronzeUserWorkspace.loopsPlaylistID)
        if let store = try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()) { store.discardImport(track.key) }
        saveSessionNow()
    }

    // MARK: Rec

    struct PendingRecording: Identifiable { let key: String; var id: String { key } }
    @BronzeModelState private(set) var recording = false
    @BronzeModelState var recordingToName: PendingRecording?
    struct RecordingExport: Identifiable { let url: URL; let origin: UUID; var id: String { url.path } }
    @BronzeModelState var recordingExport: RecordingExport?
    @BronzeModelState private(set) var recordingExportBusy: UUID?
    private var recordingKey: String?
    private var recordingWatch: Timer?

    var recordSources: Int { workspace.recordSources ?? 31 }

    func setRecordSource(_ bit: Int, enabled: Bool) {
        let next = enabled ? recordSources | bit : recordSources & ~bit
        guard next != 0, !recording else { return }
        workspace.recordSources = next == 31 ? nil : next
    }

    var nextRecordingName: String {
        let used = (workspace.playlist(BronzeUserWorkspace.myRecordPlaylistID)?.tracks ?? []).compactMap { track -> Int? in
            let parts = track.name.lowercased().replacingOccurrences(of: " ", with: "").split(separator: "-")
            guard parts.count == 2, parts[0] == "rec" else { return nil }
            return Int(parts[1])
        }
        return String(format: "Rec - %03d", (used.max() ?? 0) + 1)
    }

    /// REC só existe para quem tem a biblioteca desbloqueada.
    var recordingAvailable: Bool { BronzeRecordingSupport.available && account.libraryUnlocked }

    /// Com o CAM aberto, o REC mapeado no MIDI liga e desliga o vídeo.
    var cameraRecordToggle: (() -> Void)?

    /// CAM: o áudio interno vai junto do vídeo, com as mesmas fontes da Config Rec.
    func startCameraAudio(at url: URL) -> Bool {
        guard recordingAvailable, !recording else { return false }
        return engine.startRecording(path: url.path, sources: recordSources)
    }

    func stopCameraAudio() { _ = engine.stopRecording() }

    /// Microfone do CAM: a sessão de áudio passa a aceitar a entrada enquanto ele estiver ligado.
    func setCameraMicrophone(_ enabled: Bool) { engine.setMicrophoneCapture(enabled) }

    var cameraAudioRunning: Bool { engine.isRecording() }

    /// REC mapeado no MIDI: arma e para direto, sem a confirmação da tela.
    func toggleRecordingFromMIDI() {
        if let cameraRecordToggle, !recording { cameraRecordToggle(); return }
        if recording { stopRecording(); return }
        guard recordingAvailable, recordingToName == nil, persistenceAvailable else { return }
        startRecording()
    }

    func startRecording() {
        guard recordingAvailable, !recording, recordingToName == nil, persistenceAvailable else { return }
        do {
            let store = try BronzeUserMediaStore(session: BronzeSessionStore.applicationStore())
            let key = UUID().uuidString + "/Recording.wav"
            let url = try store.url(key)
            try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            guard engine.startRecording(path: url.path, sources: recordSources) else {
                store.discardImport(key)
                controlError = "Não foi possível iniciar a gravação. Confira se o áudio está ativo."
                return
            }
            recordingKey = key
            recording = true
            // O motor pode reiniciar o áudio (troca de interface); a gravação
            // termina sozinha e o arquivo fica fechado. Aqui só se percebe isso.
            recordingWatch = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in
                guard let self, self.recording, !self.engine.isRecording() else { return }
                self.finishRecording(seconds: nil)
            }
        } catch {
            controlError = "Não foi possível iniciar a gravação: \(error.localizedDescription)"
        }
    }

    func stopRecording() {
        guard recording else { return }
        finishRecording(seconds: engine.stopRecording())
    }

    private func finishRecording(seconds: Double?) {
        recordingWatch?.invalidate(); recordingWatch = nil
        recording = false
        guard let key = recordingKey else { return }
        recordingKey = nil
        let store = try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore())
        let size = (try? store?.url(key).resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
        guard (seconds ?? 0) >= 0, size > 44 else {
            store?.discardImport(key)
            controlError = "A gravação falhou e não foi salva."
            return
        }
        recordingToName = PendingRecording(key: key)
    }

    func saveRecording(_ pending: PendingRecording, name: String) {
        recordingToName = nil
        workspace.ensureMyRecord()
        guard let index = workspace.playlists.firstIndex(where: { $0.id == BronzeUserWorkspace.myRecordPlaylistID }) else { return }
        let track = BronzeUserTrack(name: BronzeUserWorkspace.name(String(name.prefix(80)), fallback: nextRecordingName), key: pending.key)
        workspace.playlists[index].tracks.append(track)
        saveSessionNow()
    }

    func deleteRecording(_ id: UUID) {
        guard let list = workspace.playlist(BronzeUserWorkspace.myRecordPlaylistID),
              let track = list.tracks.first(where: { $0.id == id }), !loadingLoop, !importingMedia else { return }
        removeTrack(id, playlistID: list.id)
        if let store = try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()) { store.discardImport(track.key) }
        saveSessionNow()
    }

    /// origin: a linha da lista que pediu; só ela abre o seletor de pasta.
    func exportRecording(_ id: UUID, mp3: Bool, origin: UUID) {
        guard recordingExportBusy == nil, recordingExport == nil, let track = workspace.playlist(BronzeUserWorkspace.myRecordPlaylistID)?.tracks.first(where: { $0.id == id }),
              let source = try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()).url(track.key) else { return }
        let safe = track.name.components(separatedBy: CharacterSet(charactersIn: "/\\:?%*|\"<>")).joined(separator: "-")
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        let destination = folder.appendingPathComponent(safe).appendingPathExtension(mp3 ? "mp3" : "wav")
        recordingExportBusy = origin
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var ok = (try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)) != nil
            if ok {
                ok = mp3 ? HookKeysNativeEngine.encodeMP3(fromWav: source.path, to: destination.path)
                    : (try? FileManager.default.copyItem(at: source, to: destination)) != nil
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.recordingExportBusy = nil
                if ok { self.recordingExport = RecordingExport(url: destination, origin: origin) }
                else {
                    try? FileManager.default.removeItem(at: folder)
                    self.controlError = "Não foi possível exportar a gravação."
                }
            }
        }
    }

    func finishRecordingExport() {
        // A pasta temporária foi criada só para a exportação.
        if let url = recordingExport?.url { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        recordingExport = nil
    }

    private func stopSelectedTrack() {
        if let track = selectedLoop {
            _ = engine.controlTrackId(track.id, action: "pause", seconds: 0, loop: false, playbackRate: 1, syncMetronome: false)
        }
        loopPlaying = false; selectedLoop = nil; loopPosition = 0; loopDuration = 0
        applyMetronome(restart: false)
    }

    func selectUserTrack(_ id: UUID, autoplay: Bool = false) {
        guard let list = selectedUserPlaylist, let track = list.tracks.first(where: { $0.id == id }), !loadingLoop else { return }
        guard list.id != BronzeUserWorkspace.loopsPlaylistID || account.libraryUnlocked else {
            controlError = "Desbloqueie a biblioteca para tocar os loops."; return
        }
        workspace.selectedTrack = id
        selectLoop(BundledLoop(id: 100, name: track.name, fileName: "", numerator: list.numerator,
            denominator: list.denominator, isLoop: list.isLoop, mediaKey: track.key, playlistID: list.id, trackID: id), autoplay: autoplay)
    }

    private func advanceUserTrack() {
        if workspace.playlistSidebar?.scope == "all" {
            guard playlistSidebar.autoAdvance, selectedLoop?.isLoop == false else { return }
            let tracks = allSidebarTracks
            guard let index = tracks.firstIndex(where: { $0.track.id == selectedLoop?.trackID }), tracks.indices.contains(index + 1) else { return }
            selectPlaylist(tracks[index + 1].playlist.id, preserveSidebarScope: true)
            selectUserTrack(tracks[index + 1].track.id, autoplay: true)
            return
        }
        guard let current = selectedLoop, let list = workspace.playlist(current.playlistID),
              !list.isLoop, list.autoAdvance, let index = list.tracks.firstIndex(where: { $0.id == current.trackID }),
              list.tracks.indices.contains(index + 1) else { return }
        workspace.selectedPlaylist = list.id
        selectUserTrack(list.tracks[index + 1].id, autoplay: true)
    }

    func importTracks(_ urls: [URL], playlistID: UUID) {
        guard !importingMedia, !isApplyingSnapshot, workspace.playlist(playlistID) != nil,
              !BronzeUserWorkspace.isFixed(playlistID),
              urls.count <= 2000 else { return }
        guard workspace.allLibraryTracks.count + urls.count <= 10000 else {
            controlError = "Limite de 10000 músicas na biblioteca."; return
        }
        importingMedia = true
        let access = urls.map { $0.startAccessingSecurityScopedResource() }
        audioQueue.async { [weak self] in
            defer { for (url, scoped) in zip(urls, access) where scoped { url.stopAccessingSecurityScopedResource() } }
            var imported: [BronzeUserTrack] = []
            var failures = 0
            for url in urls {
                do {
                    let store = try BronzeUserMediaStore(session: BronzeSessionStore.applicationStore())
                    let key = try store.importFile(url)
                    imported.append(BronzeUserTrack(name: BronzeUserWorkspace.name(url.deletingPathExtension().lastPathComponent, fallback: "Audio"), key: key))
                } catch { failures += 1 }
            }
            let results = imported, rejected = failures
            DispatchQueue.main.async {
                guard let self else { return }
                var library = self.workspace.allLibraryTracks
                library.append(contentsOf: results)
                self.workspace.libraryTracks = library
                if let index = self.workspace.playlists.firstIndex(where: { $0.id == playlistID }) {
                    let available = max(0, 2000 - self.workspace.playlists[index].tracks.count)
                    self.workspace.playlists[index].tracks.append(contentsOf: results.prefix(available))
                    if results.count > available { self.controlError = "Limite de 2000 músicas por playlist." }
                }
                self.importingMedia = false
                if rejected > 0 { self.controlError = "\(rejected) arquivo(s) não foram importados. Use MP3, WAV, M4A, AIFF ou CAF." }
            }
        }
    }

    func renameSynthPreset(_ index: Int, name: String, color: Int) {
        guard persistenceAvailable, !isApplyingSnapshot else { return }
        workspace.renameSynthPreset(at: index, name: name, color: color)
        saveSessionNow()
    }

    func recallSynthPreset(_ index: Int) {
        guard workspace.synthPresets.indices.contains(index), !isApplyingSnapshot else { return }
        let stored = workspace.synthPresets[index]
        let preset = stored.sound == nil ? BronzeSynthPreset.factory(index) : stored
        guard let preset, let next = preset.sound else { return }
        let envelope = next.envelope
        guard Self.sendSynth(next, engine: engine) else { controlError = "Não foi possível abrir o preset do \(BronzeSynth.displayName)."; return }
        synth = next; moduleEnvelopes[7] = envelope; workspace.activeSynthPreset = index
    }

    func resetSynthPreset(_ index: Int) {
        guard persistenceAvailable, !isApplyingSnapshot else { return }
        var updated = workspace
        guard let sound = updated.restoreFactorySynthPreset(at: index) else { return }
        if (workspace.activeSynthPreset ?? 0) == index, !setSynth(sound) { return }
        workspace = updated
        saveSessionNow()
    }

    func isFXReady(_ index: Int) -> Bool {
        workspace.fxBank == 0 ? bundledEffectsReady : readyFX.contains(workspace.fxBank * 12 + index)
    }

    func selectFXBank(_ bank: Int) {
        guard (0..<BronzePlayerLayout.fxBankCount).contains(bank), !loadingFXBank, !importingMedia else { return }
        endEffectTouches(); effectLevels.forEach { $0.update(0) }
        workspace.fxBank = bank
        loadSelectedFXBank()
    }

    private func loadSelectedFXBank() {
        guard !loadingFXBank else { return }
        let mapped = Set(midiSettings.notes.filter { $0.kind == 2 }.map { $0.bank * 12 + $0.item })
        let requested = workspace.fxBanks.enumerated().flatMap { bankIndex, bank in
            bank.pads.enumerated().compactMap { index, pad -> (Int, Int, String)? in
                guard bankIndex > 0, bankIndex < BronzePlayerLayout.fxBankCount, bankIndex == self.workspace.fxBank || mapped.contains(bankIndex * 12 + index),
                      let key = pad.key else { return nil }
                return (bankIndex, index, key)
            }
        }
        guard !requested.isEmpty else { return }
        loadingFXBank = true
        let alreadyLoaded = readyFX
        let engine = self.engine
        audioQueue.async { [weak self] in
            var loaded = Set<Int>(), missing = 0
            for (bank, index, key) in requested where !alreadyLoaded.contains(bank * 12 + index) {
                if let url = try? BronzeUserMediaStore(session: BronzeSessionStore.applicationStore()).url(key),
                   engine.loadEffect(path: url.path, bankIndex: bank, itemIndex: index) { loaded.insert(bank * 12 + index) }
                else { missing += 1 }
            }
            let ready = loaded, failed = missing
            DispatchQueue.main.async {
                self?.readyFX.formUnion(ready)
                self?.loadingFXBank = false
                if failed > 0 { self?.controlError = "\(failed) efeito(s) não puderam ser carregados." }
            }
        }
    }

    func setEffectPadGain(bank: Int, index: Int, gain: Double) {
        guard (0..<BronzePlayerLayout.fxBankCount).contains(bank), (0..<12).contains(index), gain.isFinite, !importingMedia else { return }
        let value = min(0, max(-36, gain))
        guard engine.setEffectPadGainDb(Float(value), bankIndex: bank, itemIndex: index) else { return }
        workspace.fxBanks[bank].pads[index].gainDb = value
        applyMIDISettings()
    }

    func editFX(bank: Int, index: Int, name: String, gain: Double, color: Int, triggerMode: String? = nil, gateRelease: String? = nil) {
        guard (0..<BronzePlayerLayout.fxBankCount).contains(bank), (0..<12).contains(index), gain.isFinite, !importingMedia else { return }
        workspace.fxBanks[bank].pads[index].name = BronzeUserWorkspace.name(name, fallback: "FX \(index + 1)")
        workspace.fxBanks[bank].pads[index].gainDb = min(0, max(-36, gain))
        workspace.fxBanks[bank].pads[index].color = min(7, max(0, color))
        if bank != 0 {
            if let triggerMode, ["toggle", "gate"].contains(triggerMode) { workspace.fxBanks[bank].pads[index].triggerMode = triggerMode }
            if let gateRelease, ["infinite", "continue-press"].contains(gateRelease) { workspace.fxBanks[bank].pads[index].gateRelease = gateRelease }
        }
        applyMIDISettings()
    }

    func renameFXBank(_ bank: Int, name: String) {
        guard (1..<BronzePlayerLayout.fxBankCount).contains(bank) else { return }
        workspace.fxBanks[bank].name = BronzeUserWorkspace.name(name, fallback: "FX \(bank + 1)")
    }

    func importFX(_ source: URL, bank: Int, index: Int) {
        guard (1..<BronzePlayerLayout.fxBankCount).contains(bank), (0..<12).contains(index), !importingMedia, !loadingFXBank, !isApplyingSnapshot else { return }
        importingMedia = true
        let scoped = source.startAccessingSecurityScopedResource()
        let engine = self.engine
        audioQueue.async { [weak self] in
            defer { if scoped { source.stopAccessingSecurityScopedResource() } }
            do {
                let store = try BronzeUserMediaStore(session: BronzeSessionStore.applicationStore())
                let key = try store.importFile(source)
                guard engine.loadEffect(path: try store.url(key).path, bankIndex: bank, itemIndex: index) else {
                    store.discardImport(key); throw BronzeSessionError.invalid
                }
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.workspace.fxBanks[bank].pads[index].key = key
                    self.workspace.fxBanks[bank].pads[index].name = BronzeUserWorkspace.name(source.deletingPathExtension().lastPathComponent, fallback: "FX \(index + 1)")
                    self.readyFX.insert(bank * 12 + index)
                    self.importingMedia = false
                }
            } catch {
                DispatchQueue.main.async { self?.importingMedia = false; self?.controlError = "Não foi possível importar o efeito. O anterior foi mantido." }
            }
        }
    }

    func triggerEffect(_ index: Int, pressed: Bool) {
        guard (0..<12).contains(index), isFXReady(index), !loadingFXBank else { return }
        if pressed {
            guard !pressedEffects.contains(index) else { return }
            let mode = workspace.fxBanks[workspace.fxBank].pads[index].mode(bank: workspace.fxBank)
            let active = engine.effectActivity()[workspace.fxBank * 12 + index].boolValue
            guard engine.triggerEffect(bankIndex: workspace.fxBank, itemIndex: index, enabled: mode != 1 || !active,
                gainDb: Float(workspace.fxBanks[workspace.fxBank].pads[index].gainDb)) else {
                controlError = "Não foi possível tocar o efeito."
                return
            }
            pressedEffects.insert(index)
            effectPressed[index].update(true)
            activeEffect = index
        } else {
            if workspace.fxBanks[workspace.fxBank].pads[index].mode(bank: workspace.fxBank) == 2 {
                _ = engine.triggerEffect(bankIndex: workspace.fxBank, itemIndex: index, enabled: false, gainDb: 0)
            }
            pressedEffects.remove(index)
            effectPressed[index].update(false)
            if activeEffect == index { activeEffect = pressedEffects.sorted().last }
        }
    }

    func endEffectTouches() {
        for index in pressedEffects where workspace.fxBanks[workspace.fxBank].pads[index].mode(bank: workspace.fxBank) == 2 {
            _ = engine.triggerEffect(bankIndex: workspace.fxBank, itemIndex: index, enabled: false, gainDb: 0)
        }
        pressedEffects.removeAll()
        effectPressed.forEach { $0.update(false) }
        activeEffect = nil
    }

    func setOrganDrawbar(_ index: Int, normalized: Double) {
        guard organDrawbars.indices.contains(index) else { return }
        organDrawbars[index] = normalized
        let positions = organDrawbars.map { NSNumber(value: Int(($0 * 8).rounded())) }
        _ = engine.configureOrganDrawbars(positions)
    }

    func setOrganLowerDrawbar(_ index: Int, normalized: Double) {
        guard organLowerDrawbars.indices.contains(index) else { return }
        organLowerDrawbars[index] = normalized
        _ = engine.configureOrganLowerDrawbars(organLowerDrawbars.map { NSNumber(value: Int(($0 * 8).rounded())) })
    }

    /// Map Keyboard: qual dispositivo toca o Upper e qual toca o Lower.
    func setOrganManualInputs(upper: Int, lower: Int) {
        organUpperInput = (-2...2).contains(upper) ? upper : -2
        organLowerInput = (-2...2).contains(lower) ? lower : -2
        _ = engine.setOrganManualInputs(upper: organUpperInput, lower: organLowerInput)
    }

    /// Slot de onde sai a nota do manual tocado na tela: o dispositivo dele, ou o do teclado da tela.
    func organManualSlot(lower: Bool) -> Int {
        let input = lower ? organLowerInput : organUpperInput
        return (0...2).contains(input) ? input : keyboardInputSlot
    }

    private func applyOrganManuals(_ session: BronzeNativeSession) {
        let lower = session.organLowerDrawbars ?? Array(repeating: 0, count: 9)
        organLowerDrawbars = lower.map { Double($0) / 8 }
        _ = engine.configureOrganLowerDrawbars(lower.map { NSNumber(value: $0) })
        setOrganManualInputs(upper: session.organUpperInput ?? -2, lower: session.organLowerInput ?? -2)
    }

    func setOrganRotary(_ value: BronzeOrganRotary) {
        guard (try? value.validate()) != nil,
              engine.setOrganRotaryParameters(value.speed, slowHz: Float(value.slowHz), fastHz: Float(value.fastHz), rampSeconds: Float(value.rampSeconds), depth: Float(value.depth)) else { return }
        organRotary = value
    }

    @discardableResult
    private func receiveOrganModulation(_ value: Int, from slot: Int) -> Bool {
        guard engineState == .ready, !isApplyingSnapshot, !backupBusy, moduleReceivesNotes(6),
              let speed = modulePerformance[6].rotarySpeed(forModulation: value, from: slot) else { return false }
        if organRotary.speed != speed {
            var next = organRotary
            next.speed = speed
            setOrganRotary(next)
        }
        return true
    }

    func toggleOrganRotarySpeed() {
        var next = organRotary; next.speed = organRotaryFast ? 1 : 2; setOrganRotary(next)
    }

    func toggleOrganCabinet() {
        let next = !organCabinetEnabled
        guard engine.setOrganCabinetEnabled(next) else { return }
        organCabinetEnabled = next
    }

    private func startMeters() {
        meterTimer?.invalidate()
        meterTimer = Timer.scheduledTimer(withTimeInterval: 1.0 / 30.0, repeats: true) { [weak self] _ in
            guard let self else { return }
            let now = ProcessInfo.processInfo.systemUptime
            let elapsed = now - self.lastMeterTime
            self.lastMeterTime = now
            let values = self.engine.moduleMeterLevels()
            for index in BronzePlayerLayout.moduleIDs {
                let left = index * 2 < values.count ? values[index * 2].doubleValue : 0
                let right = index * 2 + 1 < values.count ? values[index * 2 + 1].doubleValue : 0
                let meter = self.moduleLevels[index]
                if self.mainScreenCovered { meter.update(.zero); continue }
                meter.update(SIMD2(
                    BronzeMeterDisplay.smooth(peak: left, previous: meter.value.x, elapsed: elapsed),
                    BronzeMeterDisplay.smooth(peak: right, previous: meter.value.y, elapsed: elapsed)
                ))
            }
            func peak(_ offset: Int) -> Double {
                guard values.count > offset + 1 else { return 0 }
                return max(values[offset].doubleValue, values[offset + 1].doubleValue)
            }
            let fx = self.engine.effectMeterLevels().map(\.doubleValue).max() ?? 0
            // Depois dos picos dos módulos vêm master, músicas, click e pads.
            let base = BronzePlayerLayout.moduleCount * 2
            let peaks = [peak(base + 2), peak(base + 6), fx, peak(base + 4), peak(base)]
            for (meter, peak) in zip(self.outputLevels, peaks) {
                if self.mainScreenCovered { meter.update(0); continue }
                meter.update(BronzeMeterDisplay.smooth(peak: peak, previous: meter.value, elapsed: elapsed))
            }
            self.updateVocoderLevels(elapsed: elapsed)
            var drummerValues: [NSNumber] = []
            if let module = self.drummerMeterModule {
                let values = self.engine.drummerMeterLevels(module)
                drummerValues = values
                for (index, meter) in self.drummerLevels.enumerated() {
                    let left = index * 2 < values.count ? values[index * 2].doubleValue : 0
                    let right = index * 2 + 1 < values.count ? values[index * 2 + 1].doubleValue : 0
                    meter.update(SIMD2(
                        BronzeMeterDisplay.smooth(peak: left, previous: meter.value.x, elapsed: elapsed),
                        BronzeMeterDisplay.smooth(peak: right, previous: meter.value.y, elapsed: elapsed)))
                }
            }
            if let channel = self.drummerCompressorChannel {
                let offset = (BronzeDrummerKit.masterIndex + 1) * 2 + channel * 2
                for (index, meter) in self.compressorLevels.enumerated() {
                    let peak = offset + index < drummerValues.count ? drummerValues[offset + index].doubleValue : 0
                    meter.update(BronzeMeterDisplay.smooth(peak: peak, previous: meter.value, elapsed: elapsed))
                }
            } else if let module = self.compressorMeterModule {
                let analysis = self.engine.moduleAnalysis(module)
                for (index, meter) in self.compressorLevels.enumerated() {
                    let peak = index < analysis.count ? analysis[index].doubleValue : 0
                    meter.update(BronzeMeterDisplay.smooth(peak: peak, previous: meter.value, elapsed: elapsed))
                }
            }
            self.meterFrame += 1
            if self.meterFrame % 60 == 0 {
                #if targetEnvironment(macCatalyst)
                self.refreshCPUUsage()
                #endif
                var stats = vm_statistics64()
                var count = mach_msg_type_number_t(MemoryLayout<vm_statistics64>.size / MemoryLayout<integer_t>.size)
                let result = withUnsafeMutablePointer(to: &stats) { pointer in
                    pointer.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                        host_statistics64(mach_host_self(), HOST_VM_INFO64, $0, &count)
                    }
                }
                if result == KERN_SUCCESS {
                    let used = (UInt64(stats.active_count) + UInt64(stats.wire_count) + UInt64(stats.compressor_page_count)) * UInt64(vm_kernel_page_size)
                    let percent = min(100, Int((100 * Double(used) / Double(ProcessInfo.processInfo.physicalMemory)).rounded()))
                    self.memoryLive.update(percent)
                }
            }
            if self.page == .pads || self.effectMetersInSidebar {
                let levels = self.engine.effectActivity()
                let start = self.workspace.fxBank * 12
                for (index, meter) in self.effectLevels.enumerated() {
                    meter.update(start + index < levels.count ? levels[start + index].doubleValue : 0)
                }
            }
            self.refreshLoopPosition()
        }
        RunLoop.main.add(meterTimer!, forMode: .common)
    }

    private func applyMetronome(restart: Bool) {
        if loopPlaylistSelected || (loopPlaying && selectedLoop?.isLoop == true) { metronomeEnabled = false }
        _ = engine.configureMetronomeEnabled(
            metronomeEnabled,
            bpm: Float(tempo),
            volume: metronomeEnabled && mixer.enabled[3] ? pow(10, outputDb(3) / 20) : 0,
            clickSound: metronomeClickSound,
            accentEnabled: metronomeAccent,
            doubleTimeEnabled: metronomeDoubleTime,
            timeSignatureNumerator: timeSignatureNumerator,
            timeSignatureDenominator: timeSignatureDenominator,
            restart: restart
        )
    }

    private func loadBundledEffects() {
        let urls = Bundle.main.urls(
            forResourcesWithExtension: "mp3",
            subdirectory: "fx-1"
        )?.sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending } ?? []
        let engine = self.engine
        audioQueue.async { [weak self] in
            var loaded = 0
            for (index, url) in urls.prefix(12).enumerated() {
                if engine.loadEffect(path: url.path, bankIndex: 0, itemIndex: index) { loaded += 1 }
            }
            DispatchQueue.main.async {
                self?.bundledEffectsReady = loaded == 12
            }
        }
    }

    private var inactiveModules: [Int: BronzeModuleSnapshot] = [:]

    private func moduleSnapshot() -> [BronzeModuleSnapshot] {
        (0..<BronzePlayerLayout.moduleCount).map { index in
            if let parked = inactiveModules[index] { return parked }
            let url = BronzePlayerLayout.isSampleModule(index) ? moduleSoundFonts[index]?.url : nil
            let key = url.map { $0.deletingLastPathComponent().lastPathComponent + "/" + $0.lastPathComponent }
            return BronzeModuleSnapshot(soundFontKey: key, enabled: moduleEnabled[index],
                fader: moduleFaders[index], envelope: moduleEnvelopes[index], equalizer: moduleEqualizers[index],
                reverb: moduleReverbs[index], delay: moduleDelays[index], soundEffects: moduleSoundEffects[index],
                synth: index == 7 ? synth : nil, pulse: modulePulses[index], arpeggiator: moduleArpeggiators[index],
                performance: modulePerformance[index], tone: moduleTones[index], vocoder: moduleVocoders[index])
        }
    }

    private func storeActivePreset() {
        guard !isApplyingSnapshot else { return }
        // A legacy session can have an unslotted current sound. Adopt a free slot
        // before switching so that sound is never silently discarded.
        if activePreset == nil {
            let bankSlots = presetBank * 16..<(presetBank + 1) * 16
            activePreset = bankSlots.first { presets[$0].modules == nil }
                ?? presets.indices.first { BronzePlayerLayout.containsPreset($0) && presets[$0].modules == nil }
        }
        guard let index = activePreset else { return }
        if presets[index].modules == nil && presets[index].name == "Empty" { presets[index].color = BronzePresetPalette.order[index % 16] }
        presets[index].modules = modulesForSavingPreset(index)
        if presets[index].name == "Empty" { presets[index].name = "Preset" }
    }

    private func modulesForSavingPreset(_ index: Int) -> [BronzeModuleSnapshot] {
        var modules = moduleSnapshot()
        if bankFaders(index / 16).mode.sharesVolumes {
            let saved = presets[index].modules ?? BronzeModuleSnapshot.defaults
            for i in modules.indices { modules[i].fader = saved[i].fader }
        }
        return modules
    }

    private func sessionSnapshot() -> BronzeNativeSession {
        storeActivePreset()
        var session = BronzeNativeSession()
        session.workspace = workspace
        session.modules = moduleSnapshot()
        session.presets = presets
        session.bank = presetBank
        session.activePreset = activePreset
        session.selectedModule = selectedModule
        session.soloModule = soloModule
        session.organDrawbars = organDrawbars.map { Int(($0 * 8).rounded()) }
        session.organLowerDrawbars = organLowerDrawbars.map { Int(($0 * 8).rounded()) }
        session.organUpperInput = organUpperInput
        session.organLowerInput = organLowerInput
        session.organRotaryFast = organRotaryFast
        session.organRotary = organRotary
        session.organCabinetEnabled = organCabinetEnabled
        session.tempo = tempo
        session.clickSound = metronomeClickSound
        session.metronomeAccent = metronomeAccent
        session.metronomeDoubleTime = metronomeDoubleTime
        session.loopClickEnabled = loopClickEnabled
        session.numerator = timeSignatureNumerator
        session.denominator = timeSignatureDenominator
        session.padBank = selectedPadBank
        session.padLow = padFilterLow
        session.padHigh = padFilterHigh
        session.loopID = selectedLoop?.mediaKey == nil ? selectedLoop?.id : nil
        return session
    }

    private func scheduleSessionSave() {
        guard persistenceAvailable, !isApplyingSnapshot, !updatingEffects, !backupBusy else { return }
        pendingSessionSave?.cancel()
        let work = DispatchWorkItem { [weak self] in self?.saveSessionNow() }
        pendingSessionSave = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4, execute: work)
    }

    private func saveSessionNow() {
        pendingSessionSave?.cancel()
        pendingSessionSave = nil
        guard persistenceAvailable, !isApplyingSnapshot, !updatingEffects, !backupBusy else { return }
        let session = sessionSnapshot()
        persistenceQueue.async { [weak self] in
            do { try BronzeSessionStore.applicationStore().save(session) }
            catch {
                let message = error.localizedDescription
                DispatchQueue.main.async {
                    self?.persistenceAvailable = false
                    self?.controlError = "Falha ao salvar a sessão: \(message). O último arquivo salvo foi mantido."
                }
            }
        }
    }

    private func restoreSession() {
        isApplyingSnapshot = true
        let engine = self.engine
        audioQueue.async { [weak self] in
            do {
                let store = try BronzeSessionStore.applicationStore()
                let session = try store.load() ?? BronzeNativeSession()
                #if DEBUG
                NSLog("[BronzeSession] Restoring %d saved presets", session.presets.filter { $0.modules != nil }.count)
                #endif
                var fonts: [UserSoundFont?] = Array(repeating: nil, count: BronzePlayerLayout.moduleCount)
                // The bank can be shown even while the selected sound is loading.
                // Persistence stays suspended until the complete session is restored.
                DispatchQueue.main.async { [weak self] in
                    guard let self else { return }
                    self.workspace = session.workspace ?? BronzeUserWorkspace()
                    self.workspace.restoreChurchNames()
                    self.presets = session.presets
                    self.presetBank = session.bank
                    self.activePreset = session.activePreset
                }
                BronzeGlobalVelocity.shared.value = session.workspace?.globalVelocity ?? BronzeGlobalVelocityCurve()
                fonts = try Self.applySnapshot(session.modules, previous: [],
                    solo: session.soloModule, tempo: session.tempo, numerator: session.numerator,
                    denominator: session.denominator, engine: engine, store: store)
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.adoptModules(session.modules, fonts: fonts, solo: session.soloModule)
                    self.selectedModule = session.selectedModule
                    self.organDrawbars = session.organDrawbars.map { Double($0) / 8 }
                    _ = engine.configureOrganDrawbars(session.organDrawbars.map { NSNumber(value: $0) })
                    self.applyOrganManuals(session)
                    self.organCabinetEnabled = session.organCabinetEnabled
                    self.setOrganRotary(session.organRotary ?? BronzeOrganRotary(speed: session.organRotaryFast ? 2 : 1))
                    _ = engine.setOrganCabinetEnabled(session.organCabinetEnabled)
                    self.setTempo(self.hostTempo ?? session.tempo)
                    self.selectMetronomeClick(session.clickSound)
                    self.setMetronomeOptions(accent: session.metronomeAccent ?? false, doubleTime: session.metronomeDoubleTime ?? false)
                    self.setLoopClickEnabled(session.loopClickEnabled ?? true)
                    self.setTimeSignature(numerator: session.numerator, denominator: session.denominator)
                    self.selectPadBank(session.padBank)
                    self.setPadFilter(low: true, normalized: session.padLow)
                    self.setPadFilter(low: false, normalized: session.padHigh)
                    self.isApplyingSnapshot = false
                    self.applyMixer()
                    self.persistenceAvailable = true
                    // Restore selection, never autoplay a loop, pad, FX or click.
                    if let id = session.loopID, let loop = self.bundledLoops.first(where: { $0.id == id }) {
                        self.selectLoop(loop)
                    } else if let trackID = self.workspace.selectedTrack {
                        self.selectUserTrack(trackID)
                    }
                    self.loadSelectedFXBank()
                    self.applyMIDISettings()
                    self.preparePresetSounds()
                    self.retireOutdatedLibraryFonts()
                }
            } catch {
                let message = error.localizedDescription
                NSLog("[BronzeSession] Restore failed: %@", message)
                DispatchQueue.main.async {
                    self?.isApplyingSnapshot = false
                    self?.persistenceAvailable = false
                    self?.controlError = "Não foi possível restaurar a sessão: \(message) O salvamento automático está suspenso para preservar seus dados."
                }
            }
        }
    }

    func exportBackup() {
        guard persistenceAvailable, !backupBusy, !isApplyingSnapshot, !updatingEffects,
              !importingMedia, !loadingFXBank, loadingSoundFontModule == nil else { return }
        backupBusy = true
        pendingSessionSave?.cancel()
        let session = sessionSnapshot()
        let liteMode = self.liteMode
        persistenceQueue.async { [weak self] in
            do {
                let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
                try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                let url = directory.appendingPathComponent(BronzePortableBackup.filename)
                do { try BronzePortableBackup.export(session, store: BronzeSessionStore.applicationStore(), to: url,
                                                    seamless: UserDefaults.standard.bool(forKey: "bronze.seamless"), liteMode: liteMode) }
                catch { try? FileManager.default.removeItem(at: directory); throw error }
                DispatchQueue.main.async { self?.backupBusy = false; self?.backupExport = BackupExport(url: url) }
            } catch {
                DispatchQueue.main.async { self?.backupBusy = false; self?.backupMessage = "Falha ao criar backup: \(error.localizedDescription)" }
            }
        }
    }

    func exportPresetTransfer(_ target: PresetTransferTarget) {
        guard persistenceAvailable, !presetTransferBusy, !isApplyingSnapshot else { return }
        storeActivePreset()
        let kind: String, slots: [BronzePresetSlot], name: String, faders: BronzeBankFaders?
        switch target {
        case .preset(let index):
            guard presets.indices.contains(index) else { return }
            kind = "preset"; slots = [presets[index]]; faders = nil
            name = presets[index].name == "Empty" ? "Preset" : presets[index].name
        case .bank(let bank):
            guard (0..<BronzePlayerLayout.bankCount).contains(bank) else { return }
            kind = "bank"; slots = Array(presets[bank * 16..<(bank + 1) * 16]); faders = bankFaders(bank)
            name = presetBankName(bank)
        }
        let downloads = workspace.catalogDownloads ?? [:]
        presetTransferBusy = true
        presetTransferMessage = "Criando o arquivo…"
        persistenceQueue.async { [weak self] in
            do {
                let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
                try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                let url = directory.appendingPathComponent(BronzePortableBackup.transferFileName(kind: kind, name: name))
                do {
                    try BronzePortableBackup.exportTransfer(kind: kind, slots: slots, bankName: name, faders: faders,
                        catalogDownloads: downloads, store: BronzeSessionStore.applicationStore(), to: url)
                } catch { try? FileManager.default.removeItem(at: directory); throw error }
                DispatchQueue.main.async {
                    self?.presetTransferBusy = false
                    self?.presetTransferMessage = "Os mapeamentos MIDI não vão no arquivo."
                    self?.presetTransferExport = BackupExport(url: url)
                }
            } catch {
                DispatchQueue.main.async {
                    self?.presetTransferBusy = false
                    self?.presetTransferMessage = "Não foi possível exportar: \(error.localizedDescription)"
                }
            }
        }
    }

    func finishPresetTransferExport() {
        if let url = presetTransferExport?.url { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        presetTransferExport = nil
    }

    private struct PresetTransferPlan {
        let archive: BronzePortableBackup
        let rows: [[String: Any]]
        var reasons: [String?]
        let installed: [String: String]
        let downloads: [BronzeCatalogSound]
        let needed: Set<String>
        func label(_ index: Int) -> String {
            String(format: "%02d ", index + 1) + (rows[index]["name"] as? String ?? "")
        }
        var refused: [String] { reasons.enumerated().compactMap { i, reason in reason.map { "\(label(i)) (\($0))" } } }
    }

    private struct PresetTransferFailure: LocalizedError {
        let message: String
        var errorDescription: String? { message }
    }

    private func transferSoundName(_ ref: String, archive: BronzePortableBackup) -> String {
        if ref.hasPrefix("user:") {
            let file = archive.assets[ref]?["name"] ?? String(ref.dropFirst(5))
            return (file as NSString).deletingPathExtension
        }
        return account.sound(withID: String(ref.dropFirst(6)))?.name ?? String(ref.dropFirst(6))
    }

    /// Reads the file and decides, preset by preset, what can be loaded. A preset whose
    /// catalog timbre is not unlocked, or whose user SF2 is missing, is refused with the reason.
    private func planPresetTransfer(_ source: URL, target: PresetTransferTarget) async throws -> PresetTransferPlan {
        let previous = sessionSnapshot()
        let live = try BronzeSessionStore.applicationStore()
        let (archive, installed) = try await Task.detached(priority: .utility) {
            let archive = try BronzePortableBackup(url: source)
            return (archive, archive.installedKeys(in: previous, store: live))
        }.value
        guard let kind = archive.transferKind else {
            throw PresetTransferFailure(message: "Este arquivo é um backup completo. Use Importar backup para abri-lo.")
        }
        switch (target, kind) {
        case (.preset, "bank"): throw PresetTransferFailure(message: "Este arquivo é de um banco. Use Importar banco no menu do banco.")
        case (.bank, "preset"): throw PresetTransferFailure(message: "Este arquivo é de um preset. Use Import preset no menu do preset.")
        default: break
        }
        if account.categories.isEmpty { await account.loadCatalog() }
        let catalogKnown = !account.categories.isEmpty
        let rows = archive.transferRows
        var reasons: [String?] = [], needed = Set<String>(), downloads: [BronzeCatalogSound] = []
        for row in rows {
            let refs = BronzePortableBackup.rowSounds(row)
            let locked = refs.filter { ref in
                guard ref.hasPrefix("fixed:") else { return false }
                if let sound = account.sound(withID: String(ref.dropFirst(6))) { return !account.canAccess(sound) }
                // Offline without the catalog: only what is already on the device.
                return catalogKnown || installed[ref] == nil
            }
            if !locked.isEmpty {
                reasons.append((account.libraryUnlocked ? "timbre fora da biblioteca: " : "precisa da biblioteca desbloqueada: ")
                    + locked.map { transferSoundName($0, archive: archive) }.joined(separator: ", "))
                continue
            }
            let lost = refs.filter { $0.hasPrefix("user:") && installed[$0] == nil && archive.assets[$0] == nil }
            if !lost.isEmpty {
                reasons.append("o SF2 do usuário não veio no arquivo: " + lost.map { transferSoundName($0, archive: archive) }.joined(separator: ", "))
                continue
            }
            reasons.append(nil)
            needed.formUnion(refs)
        }
        for ref in needed.sorted() where ref.hasPrefix("fixed:") && installed[ref] == nil {
            if let sound = account.sound(withID: String(ref.dropFirst(6))) { downloads.append(sound) }
        }
        return PresetTransferPlan(archive: archive, rows: rows, reasons: reasons, installed: installed,
                                  downloads: downloads, needed: needed)
    }

    /// The question before the import, or (when nothing can be loaded) the reason.
    func inspectPresetTransfer(_ source: URL, target: PresetTransferTarget) async throws -> (message: String, importable: Bool) {
        let scoped = source.startAccessingSecurityScopedResource()
        defer { if scoped { source.stopAccessingSecurityScopedResource() } }
        let plan = try await planPresetTransfer(source, target: target)
        let name = plan.rows.first?["name"] as? String ?? "Preset"
        let extra = !BronzePlayerLayout.tenModules && plan.archive.usesExtraModules ? BronzePortableBackup.extraModulesNotice : ""
        switch target {
        case .preset(let index):
            if let reason = plan.reasons.first ?? nil { return ("O preset \"\(name)\" não foi carregado: \(reason).", false) }
            var text = "Substituir o preset \(index % 16 + 1) do banco \(presetBankName(index / 16)) pelo preset \"\(name)\"?"
            text += " Os mapeamentos MIDI deste preset continuam como estão."
            if !plan.downloads.isEmpty { text += " Timbres a baixar: " + plan.downloads.prefix(6).map(\.name).joined(separator: ", ") + "." }
            return (text + extra, true)
        case .bank(let bank):
            if plan.reasons.allSatisfy({ $0 != nil }) {
                return ("Nenhum preset deste banco foi carregado: " + plan.refused.joined(separator: "; ") + ".", false)
            }
            let bankName = plan.archive.transferBank?["name"] as? String ?? ""
            var text = "Substituir os presets do banco \(presetBankName(bank)) pelo banco \"\(bankName.isEmpty ? "importado" : bankName)\"?"
            text += " Os mapeamentos MIDI deste banco continuam como estão."
            if !plan.downloads.isEmpty { text += " Timbres a baixar: " + plan.downloads.prefix(6).map(\.name).joined(separator: ", ") + (plan.downloads.count > 6 ? "…" : ".") }
            if !plan.refused.isEmpty { text += " Não serão carregados (\(plan.refused.count)): " + plan.refused.joined(separator: "; ") + "." }
            return (text + extra, true)
        }
    }

    func importPresetTransfer(_ source: URL, target: PresetTransferTarget) {
        guard persistenceAvailable, !presetTransferBusy, !backupBusy, !isApplyingSnapshot, !updatingEffects,
              loadingSoundFontModule == nil, catalogDownloadTask == nil, engineState == .ready else {
            presetTransferMessage = "Aguarde a operação de áudio ou de biblioteca terminar e tente novamente."
            return
        }
        let scoped = source.startAccessingSecurityScopedResource()
        presetTransferBusy = true
        presetTransferMessage = "Importando…"
        Task {
            var created: [URL] = []
            defer {
                if scoped { source.stopAccessingSecurityScopedResource() }
                presetTransferBusy = false
            }
            do {
                var plan = try await planPresetTransfer(source, target: target)
                let live = try BronzeSessionStore.applicationStore()
                let archive = plan.archive
                var soundKeys = plan.installed, failures: [String: String] = [:]
                for ref in plan.needed.sorted() where ref.hasPrefix("user:") && soundKeys[ref] == nil {
                    do {
                        let key = try await Task.detached(priority: .utility) { try archive.extractAsset(ref, store: live) }.value
                        soundKeys[ref] = key
                        created.append(try live.soundFontURL(for: key).deletingLastPathComponent())
                    } catch { failures[ref] = "não foi possível guardar o SF2 " + transferSoundName(ref, archive: archive) }
                }
                for sound in plan.downloads.sorted(by: { ($0.byteSize ?? 0) < ($1.byteSize ?? 0) }) {
                    presetTransferMessage = "Baixando \(sound.name)…"
                    do {
                        let file = try await account.download(sound) { _, _ in }
                        defer { account.discardDownload(file) }
                        try BronzePortableBackup.checkSpace(for: 0, at: live.directory)
                        let key = UUID().uuidString + "/" + file.lastPathComponent
                        let destination = try live.soundFontURL(for: key)
                        let directory = destination.deletingLastPathComponent()
                        try await Task.detached(priority: .utility) {
                            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                            do { try FileManager.default.moveItem(at: file, to: destination) }
                            catch { try? FileManager.default.removeItem(at: directory); throw error }
                        }.value
                        created.append(directory); soundKeys["fixed:" + sound.id] = key
                        if workspace.catalogDownloads == nil { workspace.catalogDownloads = [:] }
                        if workspace.catalogInstalls == nil { workspace.catalogInstalls = [:] }
                        workspace.catalogDownloads?[sound.id] = key
                        workspace.catalogInstalls?[sound.id] = BronzeCatalogInstall(version: sound.version, objectKey: sound.objectKey)
                    } catch is CancellationError { throw CancellationError() }
                    catch { failures["fixed:" + sound.id] = "não foi possível baixar " + sound.name }
                }
                var slots: [BronzePresetSlot?] = []
                for (index, row) in plan.rows.enumerated() {
                    if plan.reasons[index] == nil {
                        let failed = BronzePortableBackup.rowSounds(row).compactMap { failures[$0] }
                        if !failed.isEmpty { plan.reasons[index] = failed.joined(separator: ", ") }
                    }
                    slots.append(plan.reasons[index] == nil ? try archive.transferSlot(row, soundKeys: soundKeys) : nil)
                }
                created.removeAll() // the SF2s now belong to the library, even if nothing below is applied
                refreshUserSoundFonts()
                let name = plan.rows.first?["name"] as? String ?? "Preset"
                switch target {
                case .preset(let index):
                    guard var slot = slots.first ?? nil else {
                        presetTransferMessage = "O preset \"\(name)\" não foi carregado: " + ((plan.reasons.first ?? nil) ?? "") + "."
                        saveSessionNow()
                        return
                    }
                    slot.faderMappings = presets[index].faderMappings
                    recallPreset(index, replacement: slot)
                    presetTransferMessage = "Preset \"\(name)\" importado."
                case .bank(let bank):
                    guard slots.contains(where: { $0 != nil }) else {
                        presetTransferMessage = "Nenhum preset foi carregado: " + plan.refused.joined(separator: "; ") + "."
                        saveSessionNow()
                        return
                    }
                    let start = bank * 16
                    var next = Array(presets[start..<(start + 16)])
                    for (i, slot) in slots.enumerated() {
                        guard var slot else { continue }
                        slot.faderMappings = next[i].faderMappings
                        next[i] = slot
                    }
                    let info = archive.transferBank ?? [:]
                    let volumes = info["masterVolumes"] as? [Double] ?? []
                    let faders = BronzeBankFaders(mode: BronzeBankFaderMode(stored: info["faderMode"] as? String ?? "") ?? bankFaders(bank).mode,
                                                  volumes: volumes.count == 8 || volumes.count == BronzePlayerLayout.moduleCount ? volumes.map(BronzePortableBackup.fader) : bankFaders(bank).volumes)
                    let bankName = String((info["name"] as? String ?? "").prefix(12))
                    let commit = { [self] in
                        presets.replaceSubrange(start..<(start + 16), with: next)
                        workspace.bankFaders = (workspace.bankFaders ?? [:]).merging([bank: faders]) { _, new in new }
                        if !bankName.isEmpty { renamePresetBank(bank, name: bankName) }
                    }
                    if let active = activePreset, active / 16 == bank {
                        recallPreset(active, replacement: next[active % 16], faders: faders, onApplied: commit)
                    } else {
                        commit(); preparePresetSounds(); saveSessionNow()
                    }
                    presetTransferMessage = "Banco \"\(bankName.isEmpty ? presetBankName(bank) : bankName)\" importado."
                        + (plan.refused.isEmpty ? "" : " Não foram carregados (\(plan.refused.count)): " + plan.refused.joined(separator: "; ") + ".")
                }
            } catch {
                for directory in created { try? FileManager.default.removeItem(at: directory) }
                presetTransferMessage = "Não foi possível importar: \(error.localizedDescription)"
            }
        }
    }

    func finishBackupExport() {
        if let url = backupExport?.url {
            // This UUID folder was created solely for the export, not the chosen destination.
            try? FileManager.default.removeItem(at: url.deletingLastPathComponent())
        }
        backupExport = nil
        scheduleSessionSave()
    }

    func inspectBackup(_ source: URL, account: BronzeNativeAccount) async throws -> String {
        if source.pathExtension.lowercased() != "zip" { return "Restaurar a sessão deste backup antigo?" }
        let scoped = source.startAccessingSecurityScopedResource()
        defer { if scoped { source.stopAccessingSecurityScopedResource() } }
        let previous = sessionSnapshot()
        let (missing, usesExtra) = try await Task.detached(priority: .utility) {
            let backup = try BronzePortableBackup(url: source)
            let installed = backup.installedKeys(in: previous, store: try .applicationStore())
            return (backup.soundIDs.filter { $0.hasPrefix("fixed:") && installed[$0] == nil }.sorted(), backup.usesExtraModules)
        }.value
        let extra = !BronzePlayerLayout.tenModules && usesExtra ? BronzePortableBackup.extraModulesNotice : ""
        if missing.isEmpty { return "Importar os bancos, os presets e os efeitos deste arquivo?" + extra }
        if account.categories.isEmpty { await account.loadCatalog() }
        let catalog = account.categories.flatMap(\.sounds)
        let names = missing.prefix(6).map { ref in catalog.first { "fixed:" + $0.id == ref }?.name ?? String(ref.dropFirst(6)) }
        return "Os timbres que faltam serão baixados da biblioteca (\(missing.count)): " + names.joined(separator: ", ")
            + (missing.count > names.count ? "…" : ".") + " Se faltar espaço, as posições dos presets que dependem deles serão preservadas." + extra
    }

    func importBackup(_ source: URL, account: BronzeNativeAccount) {
        if source.pathExtension.lowercased() != "zip" { restoreBackup(source); return }
        guard persistenceAvailable, !backupBusy, !isApplyingSnapshot, !updatingEffects, !importingMedia,
              !loadingFXBank, loadingSoundFontModule == nil, catalogDownloadTask == nil, engineState == .ready else {
            backupMessage = "Aguarde a operação de áudio ou de biblioteca terminar e tente novamente."
            return
        }
        let previous = sessionSnapshot()
        let scoped = source.startAccessingSecurityScopedResource()
        pendingSessionSave?.cancel()
        backupBusy = true; isApplyingSnapshot = true
        backupMessage = "Importando backup…"
        Task {
            var created: [URL] = []
            defer {
                if scoped { source.stopAccessingSecurityScopedResource() }
                isApplyingSnapshot = false; backupBusy = false
                preparePresetSounds()
            }
            do {
                let live = try BronzeSessionStore.applicationStore()
                let (backup, installed) = try await Task.detached(priority: .utility) {
                    try FileManager.default.createDirectory(at: live.directory, withIntermediateDirectories: true)
                    let archive = try BronzePortableBackup(url: source)
                    return (archive, archive.installedKeys(in: previous, store: live))
                }.value
                var soundKeys = installed, effectKeys: [String: String] = [:], skippedEffects = Set<String>()
                var trackKeys: [String: String] = [:]
                var ws = previous.workspace ?? BronzeUserWorkspace()
                for id in backup.assets.keys.sorted() where installed[id] == nil {
                    do {
                        let key = try await Task.detached(priority: .utility) { try backup.extractAsset(id, store: live) }.value
                        let url: URL
                        if id.hasPrefix("user:") { url = try live.soundFontURL(for: key); soundKeys[id] = key }
                        else {
                            url = try BronzeUserMediaStore(session: live).url(key)
                            if id.hasPrefix("track:") { trackKeys[id] = key }
                            else { effectKeys[id] = key }
                        }
                        created.append(url.deletingLastPathComponent())
                    } catch {
                        guard !id.hasPrefix("track:"), BronzePortableBackup.isOutOfSpace(error) else { throw error }
                        if id.hasPrefix("fx:") { skippedEffects.insert(id) }
                    }
                }
                let missing = backup.soundIDs.filter { $0.hasPrefix("fixed:") && soundKeys[$0] == nil }
                if !missing.isEmpty && account.categories.isEmpty { await account.loadCatalog() }
                // Each instrument is fetched at most once. A smaller instrument can still fit after a larger one fails.
                let sounds = account.availableLibraryDownloads.filter { missing.contains("fixed:" + $0.id) }
                    .sorted { ($0.byteSize ?? 0) < ($1.byteSize ?? 0) }
                var attempted = Set<String>()
                for sound in sounds where attempted.insert(sound.id).inserted {
                    backupMessage = "Baixando \(sound.name)…"
                    do {
                        let file = try await account.download(sound) { _, _ in }
                        defer { account.discardDownload(file) }
                        try BronzePortableBackup.checkSpace(for: 0, at: live.directory)
                        let key = UUID().uuidString + "/" + file.lastPathComponent
                        let target = try live.soundFontURL(for: key)
                        let dir = target.deletingLastPathComponent()
                        try await Task.detached(priority: .utility) {
                            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
                            do { try FileManager.default.moveItem(at: file, to: target) }
                            catch { try? FileManager.default.removeItem(at: dir); throw error }
                        }.value
                        created.append(dir); soundKeys["fixed:" + sound.id] = key
                        if ws.catalogDownloads == nil { ws.catalogDownloads = [:] }
                        if ws.catalogInstalls == nil { ws.catalogInstalls = [:] }
                        ws.catalogDownloads?[sound.id] = key
                        ws.catalogInstalls?[sound.id] = BronzeCatalogInstall(version: sound.version, objectKey: sound.objectKey)
                    } catch is CancellationError { throw CancellationError() }
                    catch { continue }
                }
                var base = previous
                base.workspace = ws
                let (session, skipped) = try backup.restored(into: base, soundKeys: soundKeys, effectKeys: effectKeys,
                                                            trackKeys: trackKeys, skippedEffects: skippedEffects)
                let engine = self.engine, audio = audioQueue
                let fonts: [UserSoundFont?] = try await withCheckedThrowingContinuation { continuation in
                    persistenceQueue.async {
                        audio.async {
                            do {
                                BronzeGlobalVelocity.shared.value = session.workspace?.globalVelocity ?? BronzeGlobalVelocityCurve()
                                let fonts = try Self.applySnapshot(session.modules, previous: previous.modules, solo: session.soloModule,
                                    tempo: session.tempo, numerator: session.numerator, denominator: session.denominator, engine: engine, store: live)
                                do { try live.save(session) } catch {
                                    BronzeGlobalVelocity.shared.value = previous.workspace?.globalVelocity ?? BronzeGlobalVelocityCurve()
                                    _ = try? Self.applySnapshot(previous.modules, previous: session.modules, solo: previous.soloModule,
                                        tempo: previous.tempo, numerator: previous.numerator, denominator: previous.denominator, engine: engine, store: live)
                                    throw error
                                }
                                continuation.resume(returning: fonts)
                            } catch { continuation.resume(throwing: error) }
                        }
                    }
                }
                created.removeAll()
                if let seamless = backup.state["seamlessPresetSwitching"] as? Bool {
                    UserDefaults.standard.set(seamless, forKey: "bronze.seamless")
                    engine.setSeamlessPresetSwitching(seamless)
                }
                stopSelectedTrack(); stopPerformanceNotes(); endEffectTouches()
                adoptModules(session.modules, fonts: fonts, solo: session.soloModule)
                if let liteMode = backup.state["liteMode"] as? Bool { setLiteMode(liteMode) }
                adoptSessionSettings(session)
                // Botão View da biblioteca.
                backup.restoreLibraryLayout()
                backup.restoreCamera()
                // Bronze Drummer: kits, kits salvos e presets de parâmetros que vieram no backup.
                if backup.restoreDrummer() {
                    drummerSavedKits = BronzeDrummerKit.loadSaved(saved: true)
                    drummerKits = BronzeDrummerKit.loadSaved()
                    BronzeDrummerPresetStore.shared.reload()
                    drummerEngine.forgetSources()
                    syncDrummerEngine()
                }
                readyFX.removeAll(); refreshUserSoundFonts(); loadSelectedFXBank()
                backupMessage = "Backup importado." + (skipped.isEmpty ? "" : " Presets ignorados por falta de timbre (\(skipped.count)): " + skipped.joined(separator: ", ") + ".")
                    + (skippedEffects.isEmpty ? "" : " Efeitos preservados por falta de espaço: \(skippedEffects.count).")
            } catch {
                for dir in created { try? FileManager.default.removeItem(at: dir) }
                BronzeGlobalVelocity.shared.value = globalVelocity
                backupMessage = "Não foi possível importar o backup: \(error.localizedDescription)"
            }
        }
    }

    func restoreBackup(_ source: URL) {
        guard !backupBusy, !isApplyingSnapshot, !updatingEffects, !importingMedia,
              !loadingFXBank, !loadingLoop, loadingSoundFontModule == nil, engineState == .ready else { return }
        backupBusy = true; isApplyingSnapshot = true
        pendingSessionSave?.cancel()
        let scoped = source.startAccessingSecurityScopedResource()
        let previous = moduleSnapshot(), engine = self.engine
        let audioWorker = audioQueue
        // Finish any earlier autosave before restoring a different session.
        persistenceQueue.async { [weak self] in
            guard let self else { if scoped { source.stopAccessingSecurityScopedResource() }; return }
            audioWorker.async { [weak self] in
                defer { if scoped { source.stopAccessingSecurityScopedResource() } }
                do {
                    let staged = try BronzeNativeBackup.stage(source)
                    defer { try? FileManager.default.removeItem(at: staged.directory) }
                    guard let session = try staged.load() else { throw BronzeSessionError.invalid }
                    let live = try BronzeSessionStore.applicationStore()
                    try BronzeNativeBackup.installAssets(from: staged, into: live)
                    // Keep a recoverable copy of the exact pre-restore settings.
                    if FileManager.default.fileExists(atPath: live.sessionURL.path) {
                        let recovery = live.directory.appendingPathComponent("BeforeRestore-" + UUID().uuidString + ".json")
                        try FileManager.default.copyItem(at: live.sessionURL, to: recovery)
                    }
                    BronzeGlobalVelocity.shared.value = session.workspace?.globalVelocity ?? BronzeGlobalVelocityCurve()
                    let fonts = try Self.applySnapshot(session.modules, previous: previous, solo: session.soloModule,
                        tempo: session.tempo, numerator: session.numerator, denominator: session.denominator, engine: engine, store: live)
                    var saveError: String?
                    do { try live.save(session) } catch { saveError = error.localizedDescription }
                    let persistenceError = saveError
                    DispatchQueue.main.async {
                        guard let self else { return }
                        self.stopSelectedTrack(); self.stopPerformanceNotes(); self.endEffectTouches(); engine.stopAllNotes()
                        self.metronomeEnabled = false
                        self.adoptModules(session.modules, fonts: fonts, solo: session.soloModule)
                        self.adoptSessionSettings(session)
                        self.readyFX.removeAll()
                        self.isApplyingSnapshot = false; self.backupBusy = false
                        self.persistenceAvailable = persistenceError == nil
                        self.refreshUserSoundFonts(); self.loadSelectedFXBank()
                        self.applyMIDISettings()
                        self.restoreTrackSelection(session)
                        if let persistenceError { self.controlError = "Backup carregado no áudio, mas não foi salvo: \(persistenceError). A sessão anterior foi preservada." }
                    }
                } catch {
                    DispatchQueue.main.async {
                        if let self { BronzeGlobalVelocity.shared.value = self.globalVelocity }
                        self?.backupBusy = false; self?.isApplyingSnapshot = false
                        self?.controlError = "Backup não restaurado: \(error.localizedDescription) A sessão anterior continua ativa."
                    }
                }
            }
        }
    }

    private func adoptSessionSettings(_ session: BronzeNativeSession) {
        workspace = session.workspace ?? BronzeUserWorkspace()
        applyMixer()
        presets = session.presets; presetBank = session.bank; activePreset = session.activePreset
        selectedModule = session.selectedModule
        organDrawbars = session.organDrawbars.map { Double($0) / 8 }
        _ = engine.configureOrganDrawbars(session.organDrawbars.map { NSNumber(value: $0) })
        applyOrganManuals(session)
        organCabinetEnabled = session.organCabinetEnabled
        setOrganRotary(session.organRotary ?? BronzeOrganRotary(speed: session.organRotaryFast ? 2 : 1)); _ = engine.setOrganCabinetEnabled(session.organCabinetEnabled)
        setTempo(session.tempo); selectMetronomeClick(session.clickSound)
        setMetronomeOptions(accent: session.metronomeAccent ?? false, doubleTime: session.metronomeDoubleTime ?? false)
        setLoopClickEnabled(session.loopClickEnabled ?? true)
        setTimeSignature(numerator: session.numerator, denominator: session.denominator)
        selectPadBank(session.padBank)
        setPadFilter(low: true, normalized: session.padLow); setPadFilter(low: false, normalized: session.padHigh)
    }

    private func restoreTrackSelection(_ session: BronzeNativeSession) {
        if let id = session.loopID, let loop = bundledLoops.first(where: { $0.id == id }) { selectLoop(loop) }
        else if let track = workspace.selectedTrack { selectUserTrack(track) }
    }

    var midiSettings: BronzeMIDISettings { workspace.midi ?? BronzeMIDISettings() }

    func setCompatibility(_ mode: BronzeCompatibilityMode) {
        guard midiSettings.mode != mode else { return }
        var next = midiSettings
        next.mode = mode
        workspace.midi = next
        queuedMIDIPreset = nil
        learningTarget = nil
        ccPrevious.removeAll()
        engine.setCompatibilityMode(next.mode.filtersEngineMessages)
    }

    /// Modo Learn Note: as notas aprendidas pelos presets (e, durante o Learn, todo Note On fora do canal 10)
    /// não chegam ao motor nem ao Bronze Drummer; a camada de MIDI nativa confere antes de tocar.
    func syncBlockedNotes() {
        let settings = midiSettings
        guard settings.mode == .note else { engine.setBlockedNotes([], learning: false); return }
        let keys = settings.controls.compactMap { target, mapping -> String? in
            guard target.hasPrefix("preset-slot:"), mapping.note == true else { return nil }
            return "\(mapping.device)|\(mapping.channel)|\(mapping.controller)"
        }
        engine.setBlockedNotes(keys, learning: learningTarget?.hasPrefix("preset-slot:") == true)
    }

    @BronzeModelState private(set) var midiLearnCandidate: BronzeCCMapping?
    @BronzeModelState private(set) var midiLearnNoteCandidate: Int?
    private var midiLearnDraftTarget: String?

    private func scopedFaderSlot(_ target: String) -> Int? {
        guard BronzeMIDITarget.isPresetScoped(target), let slot = activePreset,
              workspace.bankFaders?[slot / 16]?.mode.usesPresetMappings == true else { return nil }
        return slot
    }

    func controlMapping(_ target: String) -> BronzeCCMapping? {
        if let slot = scopedFaderSlot(target) { return presets[slot].faderMappings?[target] }
        return midiSettings.controls[target]
    }

    private func writeControlMapping(_ mapping: BronzeCCMapping?, for target: String) {
        if let slot = scopedFaderSlot(target) {
            var mappings = presets[slot].faderMappings ?? [:]
            mappings[target] = mapping
            presets[slot].faderMappings = mappings.isEmpty ? nil : mappings
        } else {
            var settings = midiSettings
            settings.controls[target] = mapping
            workspace.midi = settings
        }
        scheduleSessionSave()
    }

    func beginMIDILearnDraft(_ target: String) {
        beginMIDILearn(target)
        guard learningTarget == target else { return }
        midiLearnDraftTarget = target
        midiLearnCandidate = controlMapping(target)
        let parts = target.split(separator: ":").dropFirst().compactMap { Int($0) }
        midiLearnNoteCandidate = parts.count == 3 ? midiSettings.notes.first(where: { $0.kind == parts[0] && $0.bank == parts[1] && $0.item == parts[2] })?.note : nil
    }

    func cancelMIDILearnDraft() {
        learningTarget = nil; midiLearnDraftTarget = nil
        midiLearnCandidate = nil; midiLearnNoteCandidate = nil
    }

    func commitMIDILearnDraft(_ target: String, minimum: Double, maximum: Double, inverted: Bool) {
        guard midiLearnDraftTarget == target else { return }
        var next = midiSettings
        if target.hasPrefix("note:"), let note = midiLearnNoteCandidate {
            let parts = target.split(separator: ":").dropFirst().compactMap { Int($0) }
            guard parts.count == 3 else { return }
            next.notes.removeAll { $0.note == note || ($0.kind == parts[0] && $0.bank == parts[1] && $0.item == parts[2]) }
            next.notes.append(BronzeMIDINoteMapping(note: note, kind: parts[0], bank: parts[1], item: parts[2]))
        } else if var map = midiLearnCandidate {
            map.minimum = min(1, max(0, minimum)); map.maximum = min(1, max(map.minimum, maximum)); map.inverted = inverted
            guard (try? BronzeMIDISettings(controls: [target: map]).validate()) != nil else { return }
            writeControlMapping(map, for: target)
            cancelMIDILearnDraft()
            return
        } else { return }
        guard (try? next.validate()) != nil else { return }
        workspace.midi = next; cancelMIDILearnDraft(); applyMIDISettings()
        if target.hasPrefix("note:") { loadSelectedFXBank() }
    }

    func beginMIDILearn(_ target: String) {
        cancelMIDILearnDraft()
        // Modo 1 (CC 91) tem os presets fixos; no Modo PC Sy e no Modo Learn Note eles são aprendidos aqui.
        if midiSettings.mode == .cc91 && target.hasPrefix("preset-slot:") {
            midiLearnMessage = "Desative o modo compatibilidade."; return
        }
        learningTarget = target
        midiLearnMessage = target.hasPrefix("note:") ? "Toque a nota no canal MIDI 10."
            : midiSettings.mode == .mx61 && target.hasPrefix("preset-slot:") ? "Aperte no teclado o botão que vai abrir este preset (banco + Program Change)."
            : midiSettings.mode == .note && target.hasPrefix("preset-slot:") ? "Toque a nota (pad) ou mova o controle CC que vai abrir este preset. Nota em qualquer canal menos o 10."
            : BronzeCCMapping.acceptsProgram(target) ? "Mova o controle CC ou envie um Program Change." : "Mova o controle CC no teclado."
    }

    func clearMIDIMapping(_ target: String) {
        if midiSettings.mode == .cc91 && target.hasPrefix("preset-slot:") { midiLearnMessage = "Desative o modo compatibilidade."; return }
        var next = midiSettings
        if target.hasPrefix("note:") {
            let parts = target.split(separator: ":").dropFirst().compactMap { Int($0) }
            if parts.count == 3 { next.notes.removeAll { $0.kind == parts[0] && $0.bank == parts[1] && $0.item == parts[2] } }
        } else {
            writeControlMapping(nil, for: target)
            learningTarget = nil
            return
        }
        workspace.midi = next; learningTarget = nil; applyMIDISettings()
    }

    func setCCRange(_ target: String, minimum: Double, maximum: Double, inverted: Bool) {
        guard var map = controlMapping(target), minimum.isFinite, maximum.isFinite else { return }
        map.minimum = min(1, max(0, minimum)); map.maximum = min(1, max(map.minimum, maximum)); map.inverted = inverted
        writeControlMapping(map, for: target)
    }

    private func applyMIDISettings() {
        engine.setCompatibilityMode(midiSettings.mode.filtersEngineMessages)
        syncBlockedNotes()
        engine.clearPerformanceMappings()
        for mapping in midiSettings.notes where mapping.kind != 2 || mapping.bank < BronzePlayerLayout.fxBankCount {
            let gain = mapping.kind == 2 ? workspace.fxBanks[mapping.bank].pads[mapping.item].gainDb : 0
            engine.setPerformanceMapping(note: mapping.note, kind: mapping.kind, bankIndex: mapping.bank,
                itemIndex: mapping.item, mode: mapping.kind == 2 ? workspace.fxBanks[mapping.bank].pads[mapping.item].mode(bank: mapping.bank) : 0, gainDb: Float(gain))
        }
    }

    private func receiveLearnNote(channel: Int, note: Int, velocity: Int) {
        if velocity > 0 { acceptRangeNote(note) }
        guard let target = learningTarget, target.hasPrefix("note:"), velocity > 0 else { return }
        guard channel == 10 else { midiLearnMessage = "Use o canal MIDI 10 para Pads e FX."; return }
        let parts = target.split(separator: ":").dropFirst().compactMap { Int($0) }
        guard parts.count == 3 else { return }
        if midiLearnDraftTarget == target {
            midiLearnNoteCandidate = note; midiLearnMessage = "Nota \(note) recebida · CH 10"
            return
        }
        var next = midiSettings
        next.notes.removeAll { $0.note == note || ($0.kind == parts[0] && $0.bank == parts[1] && $0.item == parts[2]) }
        next.notes.append(BronzeMIDINoteMapping(note: note, kind: parts[0], bank: parts[1], item: parts[2]))
        guard (try? next.validate()) != nil else { return }
        workspace.midi = next; learningTarget = nil; midiLearnMessage = "Nota \(note), canal 10, mapeada."
        applyMIDISettings()
        loadSelectedFXBank()
    }

    private func receiveControl(slot: Int, device: String, channel: Int, cc: Int, value: Int) {
        if cc == 0 || cc == 32 {
            mx61Banks["\(device):\(channel)", default: MX61PerformanceBank()].receive(controller: cc, value: value)
        }
        let settings = midiSettings
        if settings.mode == .cc91 && cc == 91 {
            if (1...BronzePlayerLayout.slotsPerBank).contains(value) {
                requestMIDIPreset(slot: value - 1)
            }
            return
        }
        guard !backupBusy, !isApplyingSnapshot, engineState == .ready else { return }
        // Modo 2 · MX61: o preset aprende só o código das Performances (banco + Program Change), não CC.
        if settings.mode == .mx61, let target = learningTarget, target.hasPrefix("preset-slot:") { return }
        let wheelControlsRotary = cc == 1 && receiveOrganModulation(value, from: slot)
        if let target = learningTarget, !target.hasPrefix("note:"), BronzeMIDITarget.available.contains(where: { $0.id == target }) {
            if midiLearnDraftTarget == target {
                midiLearnCandidate = BronzeCCMapping(device: device, channel: channel, controller: cc)
                midiLearnMessage = "CC \(cc) recebido · Canal \(channel)"
                return
            }
            writeControlMapping(BronzeCCMapping(device: device, channel: channel, controller: cc), for: target)
            learningTarget = nil; midiLearnMessage = "CC \(cc), canal \(channel), mapeado."
            return
        }
        let key = "\(device):\(channel):\(cc)", now = ProcessInfo.processInfo.systemUptime
        let previous = ccPrevious[key]
        ccPrevious[key] = (value, now)
        let pressed = value >= 64 && (previous == nil || previous!.0 < 64 || now - previous!.1 >= 0.16)
        for target in BronzeMIDITarget.available {
            if wheelControlsRotary && target.id == "rotary" { continue }
            guard let mapping = controlMapping(target.id), mapping.matches(device: device, channel: channel, controller: cc),
                  target.continuous || pressed, !(settings.mode.filtersEngineMessages && target.id.hasPrefix("preset-slot:")) else { continue }
            applyMappedControl(target.id, normalized: mapping.normalized(value))
        }
    }

    private func receiveProgram(device: String, channel: Int, program: Int) {
        let bank = mx61Banks["\(device):\(channel)"] ?? MX61PerformanceBank()
        if let target = learningTarget, BronzeCCMapping.acceptsProgram(target),
           !(midiSettings.mode == .note && target.hasPrefix("preset-slot:")),
           BronzeMIDITarget.available.contains(where: { $0.id == target }) {
            var mapping = BronzeCCMapping(device: device, channel: channel, controller: program, program: true)
            // Modo 2 · MX61: o preset guarda também o banco, igual ao código das Performances do MX61.
            if midiSettings.mode == .mx61, target.hasPrefix("preset-slot:"), let msb = bank.msb {
                mapping.bankMSB = msb
                mapping.bankLSB = bank.lsb ?? 0
            }
            if midiLearnDraftTarget == target {
                midiLearnCandidate = mapping
                midiLearnMessage = "\(mapping.label) recebido · Canal \(channel)"
                return
            }
            writeControlMapping(mapping, for: target)
            learningTarget = nil; midiLearnMessage = "\(mapping.label), canal \(channel), mapeado."
            return
        }
        guard !backupBusy, !isApplyingSnapshot, engineState == .ready else { return }
        // Presets and banks learned from a Program Change (no Modo 2 · MX61, com o banco das Performances).
        for target in BronzeMIDITarget.available where BronzeCCMapping.acceptsProgram(target.id) {
            guard let mapping = controlMapping(target.id), mapping.matchesProgram(device: device, channel: channel, program: program, bank: bank),
                  !((midiSettings.mode == .cc91 || midiSettings.mode == .note) && target.id.hasPrefix("preset-slot:")) else { continue }
            applyMappedControl(target.id, normalized: 1)
        }
    }

    /// Modo Learn Note: o Learn do preset grava a nota (qualquer canal menos o 10) e a nota aprendida troca o preset.
    private func receivePresetNote(device: String, channel: Int, note: Int, velocity: Int) {
        guard midiSettings.mode == .note, channel != 10, velocity > 0 else { return }
        if let target = learningTarget, target.hasPrefix("preset-slot:"), BronzeMIDITarget.available.contains(where: { $0.id == target }) {
            let mapping = BronzeCCMapping(device: device, channel: channel, controller: note, note: true)
            if midiLearnDraftTarget == target {
                midiLearnCandidate = mapping
                midiLearnMessage = "\(mapping.label) recebida · Canal \(channel)"
                return
            }
            writeControlMapping(mapping, for: target)
            learningTarget = nil; midiLearnMessage = "\(mapping.label), canal \(channel), mapeada."
            return
        }
        guard !backupBusy, !isApplyingSnapshot, engineState == .ready else { return }
        for target in BronzeMIDITarget.available where target.id.hasPrefix("preset-slot:") {
            guard let mapping = controlMapping(target.id), mapping.matchesNote(device: device, channel: channel, note: note) else { continue }
            applyMappedControl(target.id, normalized: 1)
        }
    }

    private func requestMIDIPreset(slot: Int) {
        guard !backupBusy, engineState == .ready else { return }
        let index = presetBank * 16 + slot
        if presetRecallInProgress {
            queuedMIDIPreset = index
        } else if activePreset != index {
            recallPreset(index)
        }
    }

    private func finishPresetRecall() {
        presetRecallInProgress = false
        let next = queuedMIDIPreset
        queuedMIDIPreset = nil
        if let next, next / 16 == presetBank, activePreset != next, midiSettings.compatibility {
            recallPreset(next)
        }
    }

    /// What a mapped CC sets the target to at a point of its travel, in the
    /// target's own unit (dB, Hz, ms…), for the Learn minimum and maximum.
    func mappedControlText(_ target: String, normalized raw: Double) -> String {
        let n = min(1, max(0, raw.isFinite ? raw : 0))
        let parts = target.split(separator: ":").map(String.init)
        let module = parts.count > 1 ? Int(parts[1]) ?? 0 : 0
        let parameter = parts.count > 2 ? Int(parts[2]) ?? 0 : 0
        func decibels(_ db: Double) -> String { db <= -90 ? "−∞ dB" : String(format: "%.1f dB", db) }
        func hertz(_ hz: Double) -> String { hz >= 1000 ? String(format: "%.1f kHz", hz / 1000) : String(format: "%.0f Hz", hz) }
        func time(_ ms: Double) -> String { ms >= 1000 ? String(format: "%.1f s", ms / 1000) : String(format: "%.0f ms", ms) }
        func percent(_ value: Double) -> String { String(format: "%.0f%%", value * 100) }
        switch parts[0] {
        case "output": return decibels(n <= 0 ? -90 : -90 + n * 90)
        case "fader": return decibels(BronzeModuleGain.decibels(n * BronzeModuleGain.maximumValue))
        case "padLow", "padHigh": return hertz(20 * pow(1000, n))
        case "drawbar": return String(Int((n * 8).rounded()))
        case "performance":
            switch parts.count > 2 ? parts[2] : "" {
            case "velocity": return String(Int((n * 127).rounded()))
            case "modRate": return String(format: "%.2f Hz", 0.1 + n * 19.9)
            case "modDepth": return percent(n)
            default: return time(n * 5000)
            }
        case "arp":
            switch parts.count > 2 ? parts[2] : "" {
            case "rate": return time(20 + n * 1980)
            case "gate": return percent(0.1 + n * 0.9)
            case "swing": return percent(n * 0.75)
            default: return String(format: "%.1f dB", n * 40)
            }
        case "pulse":
            if parts.count > 2, parts[2] == "rate" { return time(20 + n * 1980) }
            guard parts.count > 2, let p = BronzePulseParameter(rawValue: parts[2]) else { return percent(n) }
            return p.definition.text(p.definition.value(n))
        case "rotaryParam":
            switch parts.count > 2 ? parts[2] : "" {
            case "Slow": return String(format: "%.2f Hz", 0.2 + n * 1.8)
            case "Fast": return String(format: "%.2f Hz", 2 + n * 8)
            case "Acceleration": return String(format: "%.1f s", 0.1 + n * 9.9)
            default: return percent(n)
            }
        case "env":
            switch EnvelopeParameter.allCases.indices.contains(parameter) ? EnvelopeParameter.allCases[parameter] : .attack {
            case .attack, .hold: return time(n * 15_000)
            case .release, .decay: return time(n * 25_000)
            case .sustain: return String(format: "%.1f dB", -60 + n * 60)
            }
        case "eq":
            var band = BronzeEQBand()
            let p = BronzeEQParameter.allCases[min(2, max(0, Int(parts.count > 3 ? parts[3] : "") ?? 0))]
            band.setNormalized(p, n)
            return band.text(p)
        case "reverb":
            if parameter == 0 || parameter == 3 { return percent(n) }
            if parameter == 2 { return BronzeReverb.lowCutText(BronzeReverb.lowCutDefinition.value(n)) }
            return percent(0.1 + n * 0.9)
        case "delay":
            guard BronzeDelayParameter.allCases.indices.contains(parameter) else { return percent(n) }
            var delay = moduleDelays.indices.contains(module) ? moduleDelays[module] : BronzeDelay()
            delay.sync = false
            delay.setNormalized(BronzeDelayParameter.allCases[parameter], n)
            return delay.text(BronzeDelayParameter.allCases[parameter], bpm: tempo)
        case "tone":
            guard BronzeToneParameter.allCases.indices.contains(parameter) else { return percent(n) }
            let definition = BronzeToneParameter.allCases[parameter].definition
            return definition.text(definition.value(n))
        case "fx":
            guard let kind = BronzeProcessorKind(rawValue: parts.count > 2 ? parts[2] : ""),
                  let p = Int(parts.count > 3 ? parts[3] : ""), kind.parameters.indices.contains(p) else { return percent(n) }
            return kind.parameters[p].text(kind.parameters[p].value(n))
        case "vocoder":
            guard BronzeVocoderParameter.allCases.indices.contains(parameter) else { return percent(n) }
            let control = BronzeVocoderParameter.allCases[parameter]
            return control.text(control.definition.value(n))
        case "catsynth":
            guard BronzeCatSynthCatalog.shared.controls.indices.contains(module) else { return percent(n) }
            let control = BronzeCatSynthCatalog.shared.controls[module]
            let definition = control.definition(default: BronzeSynth.factoryValues[module])
            let value = control.quantize(definition.value(n) / control.scale)
            if let choices = control.choices, !choices.isEmpty {
                return choices[min(choices.count - 1, max(0, Int(value.rounded() - control.min)))]
            }
            return definition.text(value * control.scale)
        default: return percent(n)
        }
    }

    private func applyMappedControl(_ target: String, normalized n: Double) {
        let parts = target.split(separator: ":").map(String.init)
        let module = parts.count > 1 ? Int(parts[1]) ?? 0 : 0
        let parameter = parts.count > 2 ? Int(parts[2]) ?? 0 : 0
        switch parts[0] {
        case "tempo": setTempo(tempo + (parts[1] == "+" ? 0.5 : -0.5))
        case "tap": tapTempo()
        case "click": toggleMetronome()
        case "transport": toggleLoopPlayback()
        case "rec": toggleRecordingFromMIDI()
        case "output": setMixerLevel(module, value: n)
        case "fader": setModuleFader(module, value: n * BronzeModuleGain.maximumValue)
        case "on": toggleModuleEnabled(module)
        case "solo": toggleModuleSolo(module)
        case "preset-slot": recallPreset(presetBank * 16 + module)
        case "bank-step": stepPresetBank(module)
        case "bank": selectPresetBank(module)
        case "padLow": setPadFilter(low: true, normalized: n)
        case "padHigh": setPadFilter(low: false, normalized: n)
        case "drawbar": setOrganDrawbar(module, normalized: n)
        case "rotary": toggleOrganRotarySpeed()
        case "cabinet": toggleOrganCabinet()
        case "performance":
            var next = modulePerformance[module]
            switch parts[2] {
            case "velocity": next.setVelocityRange(low: next.velocityFloor, high: Int((n * 127).rounded()))
            case "modRate": next.modulationRate = 0.1 + n * 19.9
            case "modDepth": next.modulationIntensity = n
            default: next.glideMs = n * 5000
            }
            setPerformance(next, moduleIndex: module)
        case "arp":
            var next = moduleArpeggiators[module]
            switch parts[2] {
            case "rate": next.rateMs = 20 + n * 1980
            case "gate": next.gate = 0.1 + n * 0.9
            case "swing": next.swing = n * 0.75
            default: next.autoFaderDepthDb = n * 40
            }
            setArpeggiator(next, moduleIndex: module)
        case "pulse":
            var next = modulePulses[module]
            if parts[2] == "rate" { next.rateMs = 20 + n * 1980 }
            else if let p = BronzePulseParameter(rawValue: parts[2]) { next[p] = p.definition.value(n) }
            setPulse(next, moduleIndex: module)
        case "rotaryParam":
            var next = organRotary
            switch parts[2] {
            case "Slow": next.slowHz = 0.2 + n * 1.8
            case "Fast": next.fastHz = 2 + n * 8
            case "Acceleration": next.rampSeconds = 0.1 + n * 9.9
            default: next.depth = n
            }
            setOrganRotary(next)
        case "env": setEnvelopeValue(EnvelopeParameter.allCases[parameter], moduleIndex: module, normalized: n)
        case "eq":
            let p = BronzeEQParameter.allCases[Int(parts[3]) ?? 0]
            editEQBand(parameter, moduleIndex: module) { $0.setNormalized(p, n) }
        case "reverb":
            var r = moduleReverbs[module]
            if parameter == 0 { r.setMix(n) } else if parameter == 2 { r.setLowCut(BronzeReverb.lowCutDefinition.value(n)) } else if parameter == 3 { r.setMod(n) } else { r.setDecay(0.1 + n * 0.9) }
            setReverb(r, moduleIndex: module)
        case "delay":
            var d = moduleDelays[module]; d.setNormalized(BronzeDelayParameter.allCases[parameter], n); setDelay(d, moduleIndex: module)
        case "tone":
            let p = BronzeToneParameter.allCases[parameter]; var t = moduleTones[module]; t[p] = p.definition.value(n); setTone(t, moduleIndex: module)
        case "fx":
            guard let kind = BronzeProcessorKind(rawValue: parts[2]), let p = Int(parts[3]) else { return }
            var effects = moduleSoundEffects[module]; effects[kind].values[p] = kind.parameters[p].value(n); setSoundEffects(effects, moduleIndex: module)
        case "vocoder":
            guard BronzeVocoderParameter.allCases.indices.contains(parameter) else { return }
            let control = BronzeVocoderParameter.allCases[parameter]
            editVocoder(module) { $0[control] = control.definition.value(n) }
        case "catsynth":
            guard let i = Int(parts[1]), BronzeCatSynthCatalog.shared.controls.indices.contains(i) else { return }
            let c = BronzeCatSynthCatalog.shared.controls[i]
            var next = synth
            next.catPatch[i] = c.quantize(c.definition(default: BronzeSynth.factoryValues[i]).value(n) / c.scale)
            setSynth(next)
        case "eqOn": var e = moduleEqualizers[module]; e.enabled.toggle(); setEqualizer(e, moduleIndex: module)
        case "reverbOn": var e = moduleReverbs[module]; e.enabled.toggle(); setReverb(e, moduleIndex: module)
        case "delayOn": var e = moduleDelays[module]; e.enabled.toggle(); setDelay(e, moduleIndex: module)
        case "pulseOn": var e = modulePulses[module]; e.enabled.toggle(); setPulse(e, moduleIndex: module)
        case "arpOn": var e = moduleArpeggiators[module]; e.enabled.toggle(); setArpeggiator(e, moduleIndex: module)
        case "chorusOn", "compressorOn", "vibesOn", "wahOn", "phaserOn", "ampOn":
            let kind: BronzeProcessorKind = parts[0] == "chorusOn" ? .chorus : parts[0] == "vibesOn" ? .vibes
                : parts[0] == "wahOn" ? .wah : parts[0] == "phaserOn" ? .phaser : parts[0] == "ampOn" ? .amp : .compressor
            var e = moduleSoundEffects[module]; e[kind].enabled.toggle(); setSoundEffects(e, moduleIndex: module)
        default: break
        }
    }

    func presetBankName(_ bank: Int) -> String { workspace.presetBankNames?[bank] ?? ["A", "B", "C", "D", "E", "F"][bank] }
    func renamePresetBank(_ bank: Int, name: String) {
        guard (0..<BronzePlayerLayout.bankCount).contains(bank) else { return }
        var names = workspace.presetBankNames ?? ["A", "B", "C", "D", "E", "F"]
        names[bank] = String(BronzeUserWorkspace.name(name, fallback: ["A", "B", "C", "D", "E", "F"][bank]).prefix(12))
        workspace.presetBankNames = names
    }

    func bankFaders(_ bank: Int) -> BronzeBankFaders {
        workspace.bankFaders?[bank] ?? BronzeBankFaders()
    }

    func setBankFaderMode(_ mode: BronzeBankFaderMode, bank: Int) {
        guard (0..<BronzePlayerLayout.bankCount).contains(bank), !isApplyingSnapshot else { return }
        var settings = bankFaders(bank)
        guard settings.mode != mode else { return }
        storeActivePreset()
        let current = activePreset.flatMap { $0 / 16 == bank ? $0 : nil }
        if mode.sharesVolumes, !settings.mode.sharesVolumes, current != nil {
            settings.volumes = moduleFaders
        }
        let restorePresetLevels = settings.mode.sharesVolumes && !mode.sharesVolumes
        settings.mode = mode
        workspace.bankFaders = (workspace.bankFaders ?? [:]).merging([bank: settings]) { _, new in new }
        if restorePresetLevels, let current, let local = presets[current].modules {
            for i in BronzePlayerLayout.moduleIDs { setModuleFader(i, value: local[i].fader) }
        }
        saveSessionNow()
    }

    func stepPresetBank(_ direction: Int) {
        selectPresetBank((presetBank + (direction < 0 ? BronzePlayerLayout.bankCount - 1 : 1)) % BronzePlayerLayout.bankCount)
    }

    func selectPresetBank(_ bank: Int) {
        guard (0..<BronzePlayerLayout.bankCount).contains(bank), !isApplyingSnapshot else { return }
        presetBank = bank
        scheduleSessionSave()
        preparePresetSounds()
    }

    func savePreset(_ index: Int, name: String, color: Int) {
        guard BronzePlayerLayout.containsPreset(index), presets.indices.contains(index), !isApplyingSnapshot, loadingSoundFontModule == nil,
              !updatingEffects, persistenceAvailable else { return }
        storeActivePreset()
        let name = String(name.trimmingCharacters(in: .whitespacesAndNewlines).prefix(40))
        presets[index] = BronzePresetSlot(name: name.isEmpty ? "Preset \(index % 16 + 1)" : name,
            color: min(15, max(0, color)), modules: modulesForSavingPreset(index), faderMappings: presets[index].faderMappings)
        activePreset = index
        let levels = bankFaders(index / 16)
        if levels.mode.sharesVolumes {
            for i in BronzePlayerLayout.moduleIDs where moduleFaders[i] != levels.volumes[i] {
                setModuleFader(i, value: levels.volumes[i])
            }
        }
        saveSessionNow()
        preparePresetSounds()
    }

    func preparePresetSounds() {
        guard engineState == .ready, !isApplyingSnapshot,
              UserDefaults.standard.bool(forKey: "bronze.seamless"),
              let store = try? BronzeSessionStore.applicationStore() else { return }
        let bank = presets.dropFirst(presetBank * 16).prefix(BronzePlayerLayout.slotsPerBank)
        let keys = Set(bank.flatMap { preset in
            (preset.modules ?? []).enumerated().filter { BronzePlayerLayout.isNormal($0.offset) }.compactMap(\.element.soundFontKey)
        })
        let paths = keys.compactMap { try? store.soundFontURL(for: $0).path }
        let usesOrgan = !liteMode && bank.contains { $0.modules?.dropFirst(6).first?.enabled == true }
        let engine = self.engine
        presetWarmQueue.async { engine.setPresetBankSounds(paths, usesOrgan: usesOrgan) }
    }

    func renamePreset(_ index: Int, name: String, color: Int) {
        guard BronzePlayerLayout.containsPreset(index), presets.indices.contains(index),
              persistenceAvailable, !isApplyingSnapshot else { return }
        let trimmed = String(name.trimmingCharacters(in: .whitespacesAndNewlines).prefix(40))
        if !trimmed.isEmpty { presets[index].name = trimmed }
        presets[index].color = min(15, max(0, color))
        saveSessionNow()
    }

    func recallPreset(_ index: Int, replacement: BronzePresetSlot? = nil,
                      faders: BronzeBankFaders? = nil, forceReload: Bool = false, onApplied: (() -> Void)? = nil) {
        guard BronzePlayerLayout.containsPreset(index), presets.indices.contains(index),
              !isApplyingSnapshot, !updatingEffects, loadingSoundFontModule == nil, engineState == .ready else { return }
        storeActivePreset()
        guard activePreset != index || replacement != nil else { saveSessionNow(); return }
        let target = replacement ?? presets[index]
        let local = target.modules ?? BronzeModuleSnapshot.defaults.map { module in
            var empty = module; empty.enabled = false; return empty
        }
        let settings = faders ?? bankFaders(index / 16)
        let modules = settings.playbackModules(local)
        isApplyingSnapshot = true
        presetRecallInProgress = true
        // A change in library access reloads every module, even with the same sounds.
        let previous = forceReload ? [] : moduleSnapshot()
        let engine = self.engine
        let bpm = tempo
        let numerator = timeSignatureNumerator, denominator = timeSignatureDenominator
        audioQueue.async { [weak self] in
            do {
                let fonts = try Self.applySnapshot(modules, previous: previous, solo: nil, tempo: bpm,
                    numerator: numerator, denominator: denominator,
                    engine: engine, store: BronzeSessionStore.applicationStore())
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.adoptModules(modules, fonts: fonts, solo: nil)
                    self.presets[index] = target
                    self.activePreset = index
                    self.isApplyingSnapshot = false
                    onApplied?()
                    self.preparePresetSounds()
                    self.saveSessionNow()
                    self.finishPresetRecall()
                }
            } catch {
                let message = error.localizedDescription
                DispatchQueue.main.async {
                    self?.isApplyingSnapshot = false
                    self?.controlError = "Não foi possível abrir o preset: \(message) O preset anterior continua ativo."
                    self?.finishPresetRecall()
                }
            }
        }
    }

    private func adoptModules(_ modules: [BronzeModuleSnapshot], fonts: [UserSoundFont?], solo: Int?) {
        for index in modules.indices where !BronzePlayerLayout.moduleIDs.contains(index) {
            inactiveModules[index] = modules[index]
        }
        adoptingVocoders = true
        moduleSoundFonts = fonts
        moduleEnabled = modules.map(\.enabled)
        moduleFaders = modules.map(\.fader)
        moduleEnvelopes = modules.enumerated().map { $0.offset == 6 ? .organ : $0.element.envelope }
        moduleEqualizers = modules.map(\.equalizer)
        moduleReverbs = modules.map(\.reverb)
        committedReverbs = moduleReverbs
        moduleDelays = modules.map(\.delay)
        committedDelays = moduleDelays
        moduleSoundEffects = modules.map { $0.soundEffects ?? BronzeSoundEffects() }
        committedSoundEffects = moduleSoundEffects
        synth = modules[7].synth ?? BronzeSynth()
        moduleEnvelopes[7] = synth.envelope
        modulePulses = modules.map { $0.pulse ?? BronzePulse() }
        moduleArpeggiators = modules.map { $0.arpeggiator ?? BronzeArpeggiator() }
        // Módulos em Global mostram e guardam a curva Global atual (a mesma que o motor recebeu).
        let global = BronzeGlobalVelocity.shared.value
        modulePerformance = modules.enumerated().map {
            ($0.element.performance ?? BronzeModulePerformance.initial($0.offset)).resolvingGlobalVelocity(global)
        }
        moduleTones = modules.map { $0.tone ?? BronzeTone() }
        let vocoders = modules.enumerated().map { index, module in
            BronzePlayerLayout.isNormal(index) && !engine.isHosted ? module.vocoder : nil
        }
        // Preset com Vocoder tira o Bronze Drummer do módulo, como um timbre.
        for index in vocoders.indices where vocoders[index] != nil && drummerKits[index] != nil { drummerKits[index] = nil }
        adoptingVocoders = false
        moduleVocoders = vocoders
        let organMod = modulePerformance[6]
        _ = engine.configureModuleModulation(6, mode: organMod.modulationMode,
            rateHz: Float(organMod.modulationRate), intensity: Float(organMod.modulationIntensity))
        soloModule = solo
        if liteMode && solo == 6 { applyModuleActivation(moduleEnabled, solo: nil) }
        // The B3 generator is shared, so change its envelope only after commit.
        let envelope = BronzeEnvelope.organ
        _ = engine.configureModuleEnvelope(6, attackMs: Float(envelope.attackMs), holdMs: Float(envelope.holdMs),
            decayMs: Float(envelope.decayMs), releaseMs: Float(envelope.releaseMs), glideMs: 0,
            sustainDb: Float(envelope.sustainDb))
    }

    nonisolated private static func applySnapshot(_ modules: [BronzeModuleSnapshot],
        previous: [BronzeModuleSnapshot], solo: Int?, tempo: Double, numerator: Int, denominator: Int,
        engine: HookKeysNativeEngine, store: BronzeSessionStore) throws -> [UserSoundFont?] {
        func audioSetupError(_ control: String, module: Int?) -> NSError {
            let location = module.map { " no módulo \(BronzePlayerLayout.moduleNumber($0))" } ?? ""
            return NSError(domain: "BronzePreset", code: 4, userInfo: [
                NSLocalizedDescriptionKey: "O motor de áudio recusou \(control)\(location)."
            ])
        }
        try BronzeNativeSession.validateModules(modules)
        let fonts: [UserSoundFont?] = try modules.enumerated().map { index, module in
            guard BronzePlayerLayout.isNormal(index), let key = module.soundFontKey else { return nil }
            let url = try store.soundFontURL(for: key)
            guard FileManager.default.fileExists(atPath: url.path) else {
                throw NSError(domain: "BronzePreset", code: 1, userInfo: [
                    NSLocalizedDescriptionKey: "SF2 ausente: \(url.lastPathComponent)."
                ])
            }
            return UserSoundFont(url: url)
        }
        guard engine.beginNativePresetTransition() else {
            throw NSError(domain: "BronzePreset", code: 2, userInfo: [
                NSLocalizedDescriptionKey: "Aguarde as notas anteriores terminarem e tente novamente."
            ])
        }
        var committed = false
        defer { if !committed { engine.cancelPresetTransition() } }
        for index in BronzePlayerLayout.moduleIDs {
            if BronzePlayerLayout.isSampleModule(index) {
                if fonts[index] != nil, let key = modules[index].soundFontKey, lockedSoundFonts.contains(key) {
                    // Blocked library sound: keep it in the preset, but silent.
                    engine.unloadSoundFont(fromModule: index)
                } else if let font = fonts[index] {
                    if previous.count != BronzePlayerLayout.moduleCount || previous[index].soundFontKey != modules[index].soundFontKey {
                        guard engine.loadSoundFont(atPath: font.url.path, moduleIndex: index) else {
                            throw NSError(domain: "BronzePreset", code: 3, userInfo: [
                                NSLocalizedDescriptionKey: "Não foi possível carregar o timbre \(font.url.lastPathComponent) no módulo \(index + 1)."
                            ])
                        }
                    }
                } else { engine.unloadSoundFont(fromModule: index) }
            }
            let module = modules[index]
            guard Self.sendPerformance(module.performance ?? BronzeModulePerformance.initial(index), moduleIndex: index,
                fontKey: module.soundFontKey, engine: engine)
            else { throw audioSetupError("configuração MIDI", module: index) }
            guard Self.sendPerformanceGlide(module.performance ?? BronzeModulePerformance.initial(index), envelope: module.envelope,
                moduleIndex: index, tempo: tempo, engine: engine),
                Self.sendTone(module.tone ?? BronzeTone(), moduleIndex: index, engine: engine) else { throw audioSetupError("glide e filtro", module: index) }
            let db = Float(BronzeModuleGain.decibels(module.fader))
            guard engine.setModuleGainDb(db, moduleIndex: index) else { throw audioSetupError("volume", module: index) }
            guard Self.sendEqualizer(module.equalizer, moduleIndex: index, engine: engine) else { throw audioSetupError("equalizador", module: index) }
            guard engine.configureReverb(index, enabled: module.reverb.enabled,
                impulse: module.reverb.impulse, mix: Float(module.reverb.mix),
                decay: Float(module.reverb.decay), lowCut: Float(module.reverb.lowCut), mod: Float(module.reverb.mod)) else { throw audioSetupError("reverb", module: index) }
            guard Self.sendDelay(module.delay, moduleIndex: index, engine: engine) else { throw audioSetupError("delay", module: index) }
            guard Self.sendSoundEffects(module.soundEffects ?? BronzeSoundEffects(), moduleIndex: index, engine: engine)
            else { throw audioSetupError("efeitos", module: index) }
            guard Self.sendPulse(module.pulse ?? BronzePulse(), moduleIndex: index, tempo: tempo,
                numerator: numerator, denominator: denominator, engine: engine) else { throw audioSetupError("pulse", module: index) }
            guard Self.sendArpeggiator(module.arpeggiator ?? BronzeArpeggiator(), moduleIndex: index, tempo: tempo,
                numerator: numerator, denominator: denominator, engine: engine) else { throw audioSetupError("arpejador", module: index) }
            if index != 6 {
                let e = module.envelope
                guard engine.configureModuleEnvelope(index, attackMs: Float(e.attackMs), holdMs: Float(e.holdMs),
                    decayMs: Float(e.decayMs), releaseMs: Float(e.releaseMs),
                    glideMs: Float((module.performance ?? BronzeModulePerformance.initial(index)).glideTime(bpm: tempo)),
                    sustainDb: Float(e.sustainDb)) else { throw audioSetupError("envelope", module: index) }
            }
        }
        guard Self.sendSynth(modules[7].synth ?? BronzeSynth(), engine: engine)
        else { throw audioSetupError("sintetizador", module: 7) }
        let mask = BronzePlayerLayout.moduleIDs.reduce(0) { mask, index in
            (solo.map { $0 == index } ?? modules[index].enabled) ? mask | (1 << index) : mask
        }
        guard engine.setModuleEnabledMask(mask), engine.setTempo(Float(tempo)), engine.commitPresetTransition() else {
            throw audioSetupError("ativação final", module: nil)
        }
        committed = true
        return fonts
    }

    private static func formatMilliseconds(_ value: Double) -> String {
        if value >= 1_000 {
            return String(format: "%.1f s", value / 1_000)
        }
        return String(format: "%.0f ms", value)
    }
}

extension Notification.Name {
    static let bronzeKeysReleaseTouches = Notification.Name("BronzeKeysReleaseTouches")
    static let bronzeKeysForeground = Notification.Name("BronzeKeysForeground")
    static let bronzeKeysStopAllNotes = Notification.Name("BronzeKeysStopAllNotes")
}

#if DEBUG && targetEnvironment(macCatalyst)
extension BronzeNativeAppModel {
    func runMIDILearnSmoke() async {
        guard ProcessInfo.processInfo.environment["BRONZE_UI_TEST"] == "1" else { return }
        let originalFrames = engine.effectiveBufferFrames
        for frames in [64, 128, 256, 512] {
            let accepted = engine.setAudioOutputDeviceId("", channels: 2, bufferFrames: frames,
                sampleRate: engine.effectiveSampleRate, preserveEngine: true)
            NSLog("[BronzeMacSmoke] BUFFER requested=%d actual=%d accepted=%d", frames,
                  engine.effectiveBufferFrames, accepted ? 1 : 0)
            precondition(accepted && engine.effectiveBufferFrames == frames)
            try? await Task.sleep(nanoseconds: 150_000_000)
        }
        _ = engine.setAudioOutputDeviceId("", channels: 2, bufferFrames: originalFrames,
            sampleRate: engine.effectiveSampleRate, preserveEngine: true)
        NSLog("[BronzeMacSmoke] BUFFER_HARDWARE_ROUNDTRIP_OK")
        let target = "env:0:0"
        let previous = controlMapping(target)
        beginMIDILearnDraft(target)
        engine.onMidiControl?(0, "smoke-midi", 1, 74, 100)
        try? await Task.sleep(nanoseconds: 30_000_000)
        precondition(midiLearnCandidate?.controller == 74 && controlMapping(target) == previous)
        cancelMIDILearnDraft()
        precondition(controlMapping(target) == previous)
        beginMIDILearnDraft(target)
        engine.onMidiControl?(0, "smoke-midi", 1, 71, 100)
        try? await Task.sleep(nanoseconds: 30_000_000)
        commitMIDILearnDraft(target, minimum: 0.2, maximum: 0.8, inverted: true)
        precondition(controlMapping(target)?.controller == 71)
        precondition(abs((controlMapping(target)?.normalized(127) ?? -1) - 0.2) < 0.001)
        engine.onMidiControl?(0, "smoke-midi", 1, 71, 127)
        try? await Task.sleep(nanoseconds: 30_000_000)
        precondition(abs(envelopeValue(.attack, moduleIndex: 0) - 0.2) < 0.001)
        let notes = midiSettings.notes
        beginMIDILearnDraft("note:1:0:0")
        engine.onMidiNote?(0, "smoke-midi", 10, 60, 100)
        try? await Task.sleep(nanoseconds: 30_000_000)
        precondition(midiLearnNoteCandidate == 60 && midiSettings.notes == notes)
        cancelMIDILearnDraft()
        precondition(midiSettings.notes == notes)
        NSLog("[BronzeMacSmoke] MIDI_DRAFT_CANCEL_CONFIRM_RANGE_AND_ROUTING_OK")
        beginMIDILearnDraft(target)
    }
}
#endif
