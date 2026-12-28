import SwiftUI
import AVFoundation

extension BronzeVocoderParameter {
    var color: Color {
        switch self {
        case .voice: return .green
        case .gate: return .yellow
        case .formant: return .pink
        case .attack: return .cyan
        case .release: return .orange
        case .consonants: return .purple
        case .mix: return .red
        case .ensemble: return .blue
        }
    }
}

/// Voz e bandas do Vocoder aberto na tela: só o desenho das barras se atualiza.
struct BronzeVocoderLevels: Equatable {
    var voice = 0.0
    var open = false
    var bands: [Double] = []
}

/// Escolha do dispositivo de entrada (do aparelho, não do preset): vazio = padrão do sistema.
enum BronzeVoiceInput {
    static let deviceKey = "bronze.audio.inputDevice"
    static let channelKey = "bronze.audio.inputChannel"
    static var device: String { UserDefaults.standard.string(forKey: deviceKey) ?? "" }
    /// -1 = todas as entradas somadas.
    static var channel: Int { UserDefaults.standard.object(forKey: channelKey) as? Int ?? -1 }
}

extension BronzeNativeAppModel {
    func isVocoder(_ index: Int) -> Bool { moduleVocoders.indices.contains(index) && moduleVocoders[index] != nil }

    /// Põe o Vocoder no módulo, no lugar do timbre ou do Drummer.
    func selectVocoder(_ index: Int) {
        guard BronzePlayerLayout.isNormal(index), !engine.isHosted, !isApplyingSnapshot, !isVocoder(index) else { return }
        // Timbre de Synth, Synth Pad ou Lead continua no módulo e vira o som do Vocoder.
        var vocoder = BronzeVocoder()
        if let sound = catalogSound(forModule: index), BronzeVocoderLibrary.accepts(sound, in: account.categories) {
            vocoder.carrier = BronzeVocoder.libraryCarrier
        } else {
            if moduleSoundFonts[index] != nil { clearSoundFont(index) }
            // O módulo estava ocupado (carregando timbre): continua como estava.
            guard moduleSoundFonts[index] == nil else { return }
        }
        drummerKits[index] = nil
        moduleVocoders[index] = vocoder
        if !moduleEnabled[index] { toggleModuleEnabled(index) }
    }

    func editVocoder(_ index: Int, _ change: (inout BronzeVocoder) -> Void) {
        guard var next = isVocoder(index) ? moduleVocoders[index] : nil else { return }
        change(&next)
        if next != moduleVocoders[index] { moduleVocoders[index] = next }
    }

    /// O som de um preset do Bronze Synth, para o Vocoder usar como onda.
    func synthPresetSound(_ index: Int) -> BronzeSynth? {
        let catalog = BronzeCatSynthCatalog.shared.presets
        if workspace.synthPresets.indices.contains(index), let sound = workspace.synthPresets[index].sound { return sound }
        return catalog.indices.contains(index) ? BronzeSynth(catPatch: catalog[index].values, holdMs: catalog[index].holdMs) : nil
    }

    /// Manda ao motor só o que mudou em cada Vocoder e abre ou fecha a entrada de voz.
    func syncVocoderEngine() {
        guard engineState == .ready, !adoptingVocoders else { return }
        let engine = self.engine
        for index in moduleVocoders.indices {
            var next = moduleVocoders[index]
            // Sem timbre da biblioteca no módulo não há o que moldar: toca o Clássico.
            if next?.carrier == BronzeVocoder.libraryCarrier, soundFont(forModule: index) == nil { next?.carrier = BronzeVocoderTimbre.classic.carrier }
            guard sentVocoders[index] != next else { continue }
            sentVocoders[index] = next
            guard BronzePlayerLayout.isNormal(index), let vocoder = next else {
                audioQueue.async { engine.removeVocoder(index) }
                continue
            }
            let patch = (vocoder.synth?.catPatch ?? []).map { NSNumber(value: $0) }
            let hold = Float(vocoder.synth?.holdMs ?? 0), options = vocoder.synth?.engineOptions ?? 0
            audioQueue.async {
                _ = engine.setVocoder(index, bands: vocoder.bands, carrier: vocoder.carrier, synthPatch: patch,
                    synthHoldMs: hold, synthOptions: options, voiceGain: Float(vocoder.voice), formant: Float(vocoder.formant),
                    attackMs: Float(vocoder.attack), releaseMs: Float(vocoder.release), consonants: Float(vocoder.consonants),
                    mix: Float(vocoder.mix), gateDb: Float(vocoder.gate), ensemble: Float(vocoder.ensemble))
            }
        }
        updateVoiceInput()
    }

    /// A entrada fica aberta enquanto o preset atual, ou algum do mesmo banco, usa o Vocoder:
    /// trocar de preset ao vivo não pode reabrir o áudio.
    func updateVoiceInput() {
        guard engineState == .ready, !engine.isHosted else { return }
        let isolate = moduleVocoders.contains { $0?.isolate == true }
        if isolate != voiceIsolationOn {
            voiceIsolationOn = isolate
            let engine = self.engine
            audioQueue.async { _ = engine.setVoiceIsolation(isolate) }
        }
        let now = moduleVocoders.contains { $0 != nil }
        let bank = presets.indices.contains(presetBank * 16 + 15) ? presets[presetBank * 16..<(presetBank + 1) * 16] : []
        let wanted = now || (voiceInputOpen && bank.contains { $0.modules?.contains { $0.vocoder != nil } == true })
        guard wanted else {
            voiceInputDenied = false
            if voiceInputOpen { applyVoiceInput(false) }
            return
        }
        switch AVCaptureDevice.authorizationStatus(for: .audio) {
        case .authorized:
            if voiceInputDenied { voiceInputDenied = false }
            if !voiceInputOpen { applyVoiceInput(true) }
        case .notDetermined:
            guard !voiceInputAsking else { return }
            voiceInputAsking = true
            AVCaptureDevice.requestAccess(for: .audio) { [weak self] _ in
                Task { @MainActor in
                    self?.voiceInputAsking = false
                    self?.updateVoiceInput()
                }
            }
        default:
            if !voiceInputDenied { voiceInputDenied = true }
        }
    }

    /// Dispositivo ou canal de entrada trocado na tela de áudio.
    func voiceInputChanged() { applyVoiceInput(voiceInputOpen) }

    private func applyVoiceInput(_ open: Bool) {
        voiceInputOpen = open
        let engine = self.engine, device = BronzeVoiceInput.device, channel = BronzeVoiceInput.channel
        audioQueue.async { _ = engine.setVoiceCapture(open, deviceId: device, channel: channel) }
        voiceInputTimer?.invalidate()
        voiceInputTimer = nil
        guard open else { return }
        // Placa desligada, religada ou rota trocada: reabre a entrada sozinho.
        voiceInputTimer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in
            Task { @MainActor in
                guard let self, self.engineState == .ready else { return }
                self.audioQueue.async { _ = engine.refreshVoiceCapture() }
            }
        }
    }

    /// Medidores do Vocoder aberto (30 vezes por segundo, junto dos outros).
    func updateVocoderLevels(elapsed: Double) {
        guard let module = vocoderMeterModule else { return }
        let values = engine.vocoderLevels(module).map(\.doubleValue)
        guard values.count > 2 else { vocoderLevels.update(BronzeVocoderLevels()); return }
        let previous = vocoderLevels.value
        let fall = pow(0.5, elapsed / 0.06)
        let bands = values.dropFirst(2).enumerated().map { index, peak in
            max(peak, (index < previous.bands.count ? previous.bands[index] : 0) * fall)
        }
        vocoderLevels.update(BronzeVocoderLevels(
            voice: BronzeMeterDisplay.smooth(peak: values[0], previous: previous.voice, elapsed: elapsed),
            open: values[1] > 0, bands: bands.map { $0 < 0.0005 ? 0 : $0 }))
    }
}

struct BronzeNativeVocoderEditor: View {
    @Environment(\.openURL) private var openURL
    @Environment(\.bronzeContentSize) private var contentSize
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    /// Abre a aba Biblioteca, ao lado desta.
    let openLibrary: () -> Void
    private var vocoder: BronzeVocoder { model.moduleVocoders.indices.contains(moduleIndex) ? model.moduleVocoders[moduleIndex] ?? BronzeVocoder() : BronzeVocoder() }
    private var compact: Bool { contentSize.height < 330 }
    private let presets = BronzeCatSynthCatalog.shared.presets.indices.map { $0 }

    var body: some View {
        VStack(spacing: compact ? 5 : 10) {
            Color.clear.overlay {
                BronzeLiveContent(source: model.vocoderLevels) { BronzeVocoderDisplay(levels: $0, bands: vocoder.bands) }
            }
            .overlay { if model.voiceInputDenied { permission } }
            .frame(minHeight: compact ? 46 : 110, maxHeight: .infinity)
            HStack(spacing: compact ? 4 : 8) {
                let timbre = BronzeVocoderTimbre.all.firstIndex { $0.carrier == vocoder.carrier }
                source(on: timbre != nil) {
                    BronzeStableMenu(title: timbre.map { BronzeVocoderTimbre.all[$0].name } ?? "Timbres",
                                     choices: BronzeVocoderTimbre.all.map(\.name), selected: timbre ?? -1) { index in
                        edit { $0.apply(BronzeVocoderTimbre.all[index]) }
                    }.accessibilityIdentifier("bronze.vocoder.timbre")
                }
                source(on: vocoder.carrier == BronzeVocoder.synthCarrier) {
                    BronzeStableMenu(title: vocoder.carrier == BronzeVocoder.synthCarrier ? "Synth: " + presetName(vocoder.synthPreset) : "Bronze Synth",
                                     choices: presets.map(presetName),
                                     selected: vocoder.carrier == BronzeVocoder.synthCarrier ? vocoder.synthPreset : -1) { index in
                        guard let sound = model.synthPresetSound(index) else { return }
                        edit { $0.carrier = BronzeVocoder.synthCarrier; $0.synthPreset = index; $0.synth = sound }
                    }.accessibilityIdentifier("bronze.vocoder.synth")
                }
                let font = model.soundFont(forModule: moduleIndex)
                choice(font?.name ?? "Biblioteca", on: font != nil && vocoder.carrier == BronzeVocoder.libraryCarrier) {
                    if font == nil || vocoder.carrier == BronzeVocoder.libraryCarrier { openLibrary() }
                    else { edit { $0.carrier = BronzeVocoder.libraryCarrier } }
                }.accessibilityIdentifier("bronze.vocoder.library")
                Text("Bandas").font(.bronzeUI(compact ? 9 : 12)).foregroundStyle(.white.opacity(0.6)).fixedSize()
                choice("16", on: vocoder.bands == 16) { edit { $0.bands = 16 } }.frame(width: compact ? 38 : 54)
                choice("32", on: vocoder.bands == 32) { edit { $0.bands = 32 } }.frame(width: compact ? 38 : 54)
                if isolationAvailable {
                    choice("Isolador " + (vocoder.isolate ? "ON" : "OFF"), on: vocoder.isolate) { edit { $0.isolate.toggle() } }
                        .frame(width: compact ? 92 : 130)
                        .accessibilityLabel("Isolador de voz").accessibilityIdentifier("bronze.vocoder.isolate")
                }
            }.frame(height: compact ? 30 : 44)
            HStack(spacing: compact ? 3 : 6) {
                ForEach(BronzeVocoderParameter.allCases, id: \.self) { parameter in
                    BronzeParameterCard(title: parameter.name, text: vocoder.text(parameter), value: Binding(
                        get: { parameter.definition.normalized(vocoder[parameter]) },
                        set: { n in edit { $0[parameter] = parameter.definition.value(n) } }),
                        tint: parameter.color, definition: parameter.definition)
                        .modifier(BronzeConfigLearn(model: model, target: "vocoder:\(moduleIndex):\(parameter.index)"))
                        .accessibilityIdentifier("bronze.vocoder.\(parameter.rawValue)")
                }
            }.frame(height: max(84, contentSize.height * 0.4))
        }
        .modifier(BronzeEffectSurface(tint: .red, fill: 0x3a1616))
        .onAppear { model.vocoderMeterModule = moduleIndex; model.updateVoiceInput() }
        .onDisappear { if model.vocoderMeterModule == moduleIndex { model.vocoderMeterModule = nil } }
    }

    private func edit(_ change: (inout BronzeVocoder) -> Void) { model.editVocoder(moduleIndex, change) }

    private func presetName(_ index: Int) -> String {
        guard model.workspace.synthPresets.indices.contains(index) else { return "Preset \(index + 1)" }
        return model.workspace.synthPresets[index].displayName(at: index)
    }

    private var isolationAvailable: Bool { model.engine.voiceIsolationAvailable() }

    private func source<Content: View>(on: Bool, @ViewBuilder content: () -> Content) -> some View {
        content().overlay(RoundedRectangle(cornerRadius: 6).stroke(on ? Color.green : .clear, lineWidth: 1.5).allowsHitTesting(false))
    }

    private func choice(_ title: String, on: Bool, action: @escaping () -> Void) -> some View {
        Button(title, action: action)
            .buttonStyle(BronzeDeckButtonStyle(palette: on ? .green : .grey, selected: on, size: compact ? 10 : 13))
            .accessibilityAddTraits(on ? .isSelected : [])
    }

    private var permission: some View {
        VStack(spacing: 8) {
            Text("O Vocoder precisa do microfone").font(.bronzeUI(compact ? 12 : 16))
            Button("Abrir Ajustes") {
                #if targetEnvironment(macCatalyst)
                let address = "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone"
                #else
                let address = UIApplication.openSettingsURLString
                #endif
                if let url = URL(string: address) { openURL(url) }
            }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(width: 170, height: compact ? 26 : 36)
        }.frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.black.opacity(0.75)).cornerRadius(12)
    }
}

/// Timbres da biblioteca que servem para o Vocoder: só Synth, Synth Pad e Lead.
enum BronzeVocoderLibrary {
    private static let names = ["synth", "synth pad", "lead"]
    static func sections(_ categories: [BronzeCatalogCategory]) -> [BronzeLibraryFolder.Section] {
        names.compactMap { name in
            let found = categories.filter { $0.name.trimmingCharacters(in: .whitespaces).lowercased() == name }
            guard let first = found.first else { return nil }
            return BronzeLibraryFolder.Section(id: first.id, name: first.name, color: first.color, sounds: found.flatMap(\.sounds))
        }
    }
    static func accepts(_ sound: BronzeCatalogSound, in categories: [BronzeCatalogCategory]) -> Bool {
        sections(categories).contains { $0.sounds.contains { $0.id == sound.id } }
    }
}

/// Barras das bandas (grave à esquerda) e, no lado, a voz que está entrando.
struct BronzeVocoderDisplay: View {
    let levels: BronzeVocoderLevels
    let bands: Int
    var body: some View {
        HStack(spacing: 8) {
            VStack(spacing: 3) {
                BronzeMiniMeter(level: levels.voice).frame(width: 14)
                Circle().fill(levels.open ? Color.green : Color.white.opacity(0.18)).frame(width: 7, height: 7)
            }
            Canvas { context, size in
                let count = max(1, bands), gap: CGFloat = count > 16 ? 2 : 4
                let width = max(1, (size.width - CGFloat(count - 1) * gap) / CGFloat(count))
                for index in 0..<count {
                    let level = index < levels.bands.count ? levels.bands[index] : 0
                    // -48 dB embaixo, 0 dB em cima.
                    let height = level > 0 ? max(0, min(1, 1 + 20 * log10(level) / 48)) : 0
                    let x = CGFloat(index) * (width + gap)
                    let track = CGRect(x: x, y: 0, width: width, height: size.height)
                    context.fill(Path(roundedRect: track, cornerRadius: 2), with: .color(.white.opacity(0.05)))
                    let bar = CGRect(x: x, y: size.height * (1 - height), width: width, height: size.height * height)
                    let hue = 0.98 - 0.36 * Double(index) / Double(max(1, count - 1))
                    context.fill(Path(roundedRect: bar, cornerRadius: 2), with: .color(Color(hue: hue, saturation: 0.75, brightness: 1)))
                }
            }
        }
        .padding(8).background(Color(bronzeHex: 0x0c0a0d)).cornerRadius(12)
        .accessibilityElement(children: .ignore).accessibilityLabel("Voz e bandas do Vocoder")
    }
}
