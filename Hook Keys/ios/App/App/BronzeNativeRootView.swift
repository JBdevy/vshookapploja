import SwiftUI
import UIKit
import UniformTypeIdentifiers

struct BronzeNativeRootView: View {
    @StateObject private var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    @Environment(\.scenePhase) private var scenePhase
    let phoneLandscapeLayout: BronzePhoneLandscapeLayout
    private struct LibraryTarget: Identifiable { let id: Int }
    @State private var libraryTarget: LibraryTarget?
    @State private var presetTarget: LibraryTarget?
    @State private var fxTarget: LibraryTarget?
    @State private var effectEditMode = false
    @State private var showBackup = false
    @State private var showMIDI = false
    #if DEBUG && targetEnvironment(macCatalyst)
    @State private var smokeLearn = false
    #endif
    @State private var showModuleEditor = false
    @State private var showModuleIO = false
    @State private var showPadFilter = false
    @State private var showOrgan = false
    @State private var showDrummer = false
    @State private var showTracks = false
    @State private var showSettings = false
    @State private var welcomePending = !BronzePlayerLayout.mobile
    @State private var loadingFinished = false
    private enum ModulePage: Equatable {
        case performance, tone, general, envelope, vocoder, vocoderLibrary, equalizer, reverb, delay, synth, pulse, arpeggiator, processor(BronzeProcessorKind)

        static func initial(for module: Int) -> Self { module == 7 ? .general : .envelope }
    }
    @State private var confirmModuleReset = false
    @State private var synthResetIndex = 0
    @State private var performanceSection = 1
    @State private var modulePage: ModulePage = .envelope

    init(account: BronzeNativeAccount, phoneLandscapeLayout: BronzePhoneLandscapeLayout,
         model: BronzeNativeAppModel? = nil) {
        self.account = account
        self.phoneLandscapeLayout = phoneLandscapeLayout
        // O Audio Unit cria o modelo junto com o plugin: ele toca com a janela fechada.
        _model = StateObject(wrappedValue: model ?? BronzeNativeAppModel(account: account))
        _welcomePending = State(initialValue: !BronzePlayerLayout.mobile && !BronzeHost.isAudioUnit)
        // Reabrir a janela do Audio Unit com o motor já tocando não repete a abertura.
        _loadingFinished = State(initialValue: model?.engineState == .ready)
    }

    var body: some View {
        ZStack {
            BronzeScreenBackground()
            if case .failed(let message) = model.engineState {
                failureView(message)
            } else if model.engineState == .ready && loadingFinished {
                ZStack {
                    playerView
                        .allowsHitTesting(!welcomePending)
                        .accessibilityHidden(welcomePending)
                    if welcomePending {
                        BronzeNativeWelcomeView(name: "Músico") {
                            welcomePending = false
                        }
                        .zIndex(1)
                    }
                }
            } else {
                BronzeNativeLoadingView(isReady: model.engineState == .ready) {
                    loadingFinished = true
                }
            }
        }
        .preferredColorScheme(.dark)
        .task {
            model.start()
            await account.loadCatalog()
            await account.verifyLibraryAccess()
        }
        // Checked again whenever the app comes back: a block applies on the next connection.
        .onChange(of: scenePhase) { phase in
            if phase == .active { Task { await account.verifyLibraryAccess() } }
        }
        .task { await account.observeApplePurchases() }
        .onAppear { account.refreshSharedUnlock() }
        .onChange(of: model.engineState) { state in if state == .idle { model.start() } }
        .onDisappear { model.stopPerformanceNotes() }
        #if DEBUG && targetEnvironment(macCatalyst)
        .onReceive(NotificationCenter.default.publisher(for: BronzeMacSmoke.navigate)) { message in
            guard ProcessInfo.processInfo.environment["BRONZE_UI_TEST"] == "1" else { return }
            loadingFinished = true; welcomePending = false
            fxTarget = message.object as? String == "fxEditor" ? LibraryTarget(id: 0) : nil
            showModuleEditor = false; showSettings = false
            smokeLearn = message.object as? String == "learn"
            if smokeLearn { Task { try? await Task.sleep(nanoseconds: 500_000_000); await model.runMIDILearnSmoke() } }
            presetTarget = message.object as? String == "preset" ? LibraryTarget(id: 0) : nil
            if message.object as? String == "eq" { model.selectModule(0); modulePage = .equalizer; showModuleEditor = true }
            if message.object as? String == "settings" { showSettings = true }
            NSLog("[BronzeMacSmoke] audioReady=%d", model.engine.audioOutputReady())
        }
        .fullScreenCover(isPresented: $smokeLearn) { Group { BronzeMIDILearnDialog(model: model, target: "env:0:0") }.bronzePhoneMargins() }
        #endif
        .fullScreenCover(item: $libraryTarget) { target in Group {
            BronzeNativeSoundFontLibrary(model: model, account: account, moduleIndex: target.id).bronzePhoneZoom(1.35, needed: 540)
        }.bronzePhoneMargins() }
        .fullScreenCover(item: $presetTarget) { target in Group {
            BronzeNativePresetEditor(model: model, index: target.id)
        }.bronzePhoneMargins() }
        .fullScreenCover(item: $fxTarget) { target in Group { BronzeNativeFXEditor(model: model, initialIndex: target.id) }.bronzePhoneMargins() }
        .sheet(isPresented: $showBackup) { BronzeNativeBackupPanel(model: model, account: account).bronzePhoneKeyboard() }
        .sheet(isPresented: $showMIDI) { BronzeNativeMIDIPanel(model: model).bronzePhoneKeyboard() }
        .alert("Controle do módulo", isPresented: Binding(
            get: { model.controlError != nil },
            set: { if !$0 { model.controlError = nil } }
        )) {
            Button("OK") { model.controlError = nil }
        } message: {
            Text(model.controlError ?? "")
        }
        .alert("Biblioteca bloqueada", isPresented: Binding(
            get: { account.libraryRevokedMessage != nil },
            set: { if !$0 { account.libraryRevokedMessage = nil } }
        )) {
            Button("OK") { account.libraryRevokedMessage = nil }
        } message: {
            Text(account.libraryRevokedMessage ?? "")
        }
    }

    private func failureView(_ message: String) -> some View {
        VStack(spacing: 18) {
            Text("Não foi possível preparar o Bronze Keys")
                .font(.title2.bold())
            Text(message).foregroundStyle(.secondary).multilineTextAlignment(.center)
            Button("Tentar novamente") { loadingFinished = false; welcomePending = !BronzePlayerLayout.mobile; model.retry() }
                .buttonStyle(BronzeButtonStyle(active: true))
        }
        .padding(30)
    }

    /// Modais opacos de tela cheia: com um deles aberto, a tela principal fica congelada.
    private var mainScreenCovered: Bool {
        showModuleEditor || showDrummer || showOrgan || showTracks || showSettings || libraryTarget != nil
    }

    private var playerView: some View {
        BronzeCoverFreeze(covered: mainScreenCovered) {
        BronzeNativePlayerView(model: model, gate: model.coverGate, phoneLandscapeLayout: phoneLandscapeLayout, openModule: { index in
            guard model.moduleIsAvailable(index) else { return }
            model.selectModule(index)
            if model.isDrummer(index) { showDrummer = true; return }
            modulePage = model.isVocoder(index) ? .vocoder : .initial(for: index); showModuleEditor = true
        }, openSound: { index in
            guard model.moduleIsAvailable(index) else { return }
            model.selectModule(index)
            if index == 6 { showOrgan = true }
            else if index == 7 { modulePage = .synth; showModuleEditor = true }
            else { libraryTarget = LibraryTarget(id: index) }
        }, openPreset: { presetTarget = LibraryTarget(id: $0) },
        openTracks: { showTracks = true }, openSettings: { showSettings = true }) { performancePads }
        }
        .equatable()
        .onChange(of: mainScreenCovered) { model.setMainScreenCovered($0) }
        .fullScreenCover(isPresented: $showModuleEditor) { Group {
            if modulePage == .synth {
                BronzeNativeModal(title: BronzeSynth.displayName, scrollable: false) { BronzeNativeSynthEditor(model: model) }
            } else {
                moduleEditor.environment(\.bronzeConfigurationBorders, true).bronzePhoneZoom(1.1, needed: 680)
            }
        }.bronzePhoneMargins() }
        .fullScreenCover(isPresented: $showDrummer) { Group {
            if BronzePlayerLayout.desktopLook || BronzePlayerLayout.runsOnIPad {
                BronzeDrummerEditor(model: model, moduleIndex: model.selectedModule)
            } else {
                BronzeDrummerPhoneFit { BronzeDrummerEditor(model: model, moduleIndex: model.selectedModule) }
            }
        }.bronzePhoneMargins() }
        .fullScreenCover(isPresented: $showOrgan) { Group {
            BronzeNativeModal(title: "Organ · Bronze B3", scrollable: false) { BronzeFittedEditor { organEditor } }
        }.bronzePhoneMargins() }
        .fullScreenCover(isPresented: $showTracks) { Group {
            loopLibrary
        }.bronzePhoneMargins() }
        .fullScreenCover(isPresented: $showSettings) { Group { BronzeNativeSettingsView(model: model, account: account) }.bronzePhoneMargins() }
    }

    private var moduleEditor: some View {
        GeometryReader { bounds in
        let compact = bounds.size.height < 480
        VStack(spacing: compact ? 4 : 10) {
            Text(model.selectedModule == 6 ? "Bronze B3" : model.selectedModule == 7 ? BronzeSynth.displayName : model.isVocoder(model.selectedModule) ? BronzeVocoder.displayName : model.moduleSoundFonts[model.selectedModule]?.name ?? "Módulo \(model.selectedModule + 1)")
                .font(.bronzeUI(compact ? 12 : 17)).lineLimit(1).frame(height: compact ? 16 : 24)
            // 12 páginas não cabem lado a lado: a barra rola na horizontal e os botões só
            // esticam quando sobra largura. Ela é uma view própria: rolar não redesenha a tela toda.
            BronzeScrollingTabBar(selectedID: String(describing: modulePage)) {
                // Organ (Bronze B3) sem Config: o dispositivo de cada manual fica no Map Keyboard.
                if model.selectedModule != 6 {
                    Button("Config") { showModuleIO = true }
                        .buttonStyle(BronzeConfigTabStyle(palette: .green, selected: false, size: Self.tabText))
                        .frame(minWidth: Self.tabWidth(compact), maxWidth: .infinity, maxHeight: .infinity)
                        .id("module-config")
                }
                if model.isVocoder(model.selectedModule) {
                    moduleTab(BronzeVocoder.displayName, page: .vocoder, color: .red, compact: compact)
                    moduleTab("Biblioteca", page: .vocoderLibrary, color: .green, compact: compact)
                }
                if model.selectedModule == 7 { moduleTab("Geral", page: .general, color: .bronze, compact: compact) }
                else { moduleTab("Envelope", page: .envelope, color: .bronze, compact: compact) }
                moduleTab("EQ", page: .equalizer, color: .cyan, compact: compact)
                if model.selectedModule != 6 { moduleTab("Compressor", page: .processor(.compressor), color: .yellow, compact: compact) }
                moduleTab("Chorus", page: .processor(.chorus), color: .purple, compact: compact)
                moduleTab("Wah", page: .processor(.wah), color: .pink, compact: compact)
                moduleTab("Phaser", page: .processor(.phaser), color: .blue, compact: compact)
                moduleTab("Amp", page: .processor(.amp), color: .red, compact: compact)
                if model.selectedModule != 6 { moduleTab("Vibes", page: .processor(.vibes), color: .bronze, compact: compact) }
                moduleTab("Reverb", page: .reverb, color: .green, compact: compact)
                moduleTab("Delay", page: .delay, color: .purple, compact: compact)
                if model.selectedModule != 6 { moduleTab("Arpeggiator", page: .arpeggiator, color: .pink, compact: compact) }
                moduleTab("Pulse", page: .pulse, color: .red, compact: compact)
            }.frame(height: (BronzePlayerLayout.scaledDesktop ? 60 : compact ? 28 : 34) + 6)
            GeometryReader { workspace in
            Group {
            switch modulePage {
            case .tone:
                BronzeNativeToneEditor(model: model, moduleIndex: model.selectedModule).id(model.selectedModule)
            case .performance:
                BronzeNativePerformanceEditor(model: model, moduleIndex: model.selectedModule, section: performanceSection).id(model.selectedModule)
            case .arpeggiator:
                if model.selectedModule != 6 {
                    BronzeNativeArpeggiatorEditor(model: model, moduleIndex: model.selectedModule).id(model.selectedModule)
                } else { envelopeEditor }
            case .pulse: BronzeNativePulseEditor(model: model, moduleIndex: model.selectedModule).id(model.selectedModule)
            case .synth:
                if model.selectedModule == 7 { BronzeNativeSynthEditor(model: model) }
                else { envelopeEditor }
            case .processor(let kind):
                if model.selectedModule != 6 || kind.allowedOnOrgan {
                    BronzeNativeProcessorEditor(model: model, moduleIndex: model.selectedModule, kind: kind)
                        .id("\(model.selectedModule)-\(kind.rawValue)")
                } else { envelopeEditor }
            case .equalizer:
                BronzeNativeEqualizerEditor(model: model, moduleIndex: model.selectedModule)
                    .id(model.selectedModule)
            case .vocoder:
                if model.isVocoder(model.selectedModule) {
                    BronzeNativeVocoderEditor(model: model, moduleIndex: model.selectedModule) { modulePage = .vocoderLibrary }.id(model.selectedModule)
                } else { envelopeEditor }
            case .vocoderLibrary:
                if model.isVocoder(model.selectedModule) {
                    BronzeVocoderLibraryPage(model: model, account: account, moduleIndex: model.selectedModule).id(model.selectedModule)
                } else { envelopeEditor }
            case .reverb:
                BronzeNativeReverbEditor(model: model, moduleIndex: model.selectedModule)
                    .id(model.selectedModule)
            case .delay:
                BronzeNativeDelayEditor(model: model, moduleIndex: model.selectedModule)
                    .id(model.selectedModule)
            case .general, .envelope:
                BronzeModuleEnvelopeGrid(model: model, index: model.selectedModule) { modulePage = .tone }
            }
            }.environment(\.bronzeContentSize, workspace.size)
            }.frame(maxHeight: .infinity)
            if model.selectedModule != 6 && modulePage != .performance && modulePage != .synth && modulePage != .equalizer {
                BronzeModulePerformanceCards(model: model, index: model.selectedModule) { section in performanceSection = section; modulePage = .performance }
            }
            HStack(spacing: compact ? 6 : 12) {
                Button("Voltar") {
                    if modulePage == .performance || modulePage == .tone { modulePage = .initial(for: model.selectedModule) }
                    else { showModuleEditor = false }
                }.buttonStyle(BronzeConfigActionStyle(kind: .back))
                if let enabled = modulePageEnabled {
                    Button(enabled ? "ON" : "OFF") { setModulePageEnabled(!enabled) }
                        .buttonStyle(BronzeConfigActionStyle(kind: enabled ? .on : .off))
                }
                Button("Reset") {
                    synthResetIndex = model.workspace.activeSynthPreset ?? 0
                    confirmModuleReset = true
                }
                    .buttonStyle(BronzeConfigActionStyle(kind: .reset))
            }.frame(height: compact ? 38 : 54)
        }
        .environment(\.bronzeContentSize, bounds.size)
        }.padding(10).background(BronzeScreenBackground()).preferredColorScheme(.dark)
            .fullScreenCover(isPresented: $showModuleIO) { Group {
                BronzeModuleConfigDialog(model: model, index: model.selectedModule) { showModuleIO = false }
            }.bronzePhoneMargins() }
            .alert(modulePage == .synth ? "Restaurar o preset “\(model.workspace.synthPresets[synthResetIndex].displayName(at: synthResetIndex))”?" : "Restaurar os parâmetros desta página?", isPresented: $confirmModuleReset) {
                Button("Cancelar", role: .cancel) {}
                Button("Restaurar", role: .destructive) { resetModulePage() }
            } message: {
                if modulePage == .synth { Text("O som, o nome e a cor deste preset voltarão aos valores de fábrica.") }
            }
    }

    // Barra de abas: no iPhone os botões são do tamanho do dedo e a barra rola de lado.
    private static let tabText: CGFloat = BronzePlayerLayout.scaledDesktop ? 17 : 10
    private static func tabWidth(_ compact: Bool) -> CGFloat { BronzePlayerLayout.scaledDesktop ? 136 : compact ? 74 : 96 }

    private func moduleTab(_ label: String, page: ModulePage, color: BronzeDeckPalette, compact: Bool) -> some View {
        Button(label) { modulePage = page }
            .buttonStyle(BronzeConfigTabStyle(palette: color, selected: modulePage == page, size: Self.tabText))
            .frame(minWidth: Self.tabWidth(compact), maxWidth: .infinity, maxHeight: .infinity)
            .id(String(describing: page))
    }

    private var modulePageEnabled: Bool? {
        let i = model.selectedModule
        switch modulePage {
        case .equalizer: return model.moduleEqualizers[i].enabled
        case .reverb: return model.moduleReverbs[i].enabled
        case .delay: return model.moduleDelays[i].enabled
        case .processor(let kind): return model.moduleSoundEffects[i][kind].enabled
        case .pulse: return model.modulePulses[i].enabled
        case .arpeggiator: return model.moduleArpeggiators[i].enabled
        default: return nil
        }
    }
    private func setModulePageEnabled(_ enabled: Bool) {
        let i = model.selectedModule
        switch modulePage {
        case .equalizer: var v = model.moduleEqualizers[i]; v.enabled = enabled; model.setEqualizer(v, moduleIndex: i)
        case .reverb: var v = model.moduleReverbs[i]; v.enabled = enabled; model.setReverb(v, moduleIndex: i)
        case .delay: var v = model.moduleDelays[i]; v.enabled = enabled; model.setDelay(v, moduleIndex: i)
        case .processor(let kind): var v = model.moduleSoundEffects[i]; v[kind].enabled = enabled; model.setSoundEffects(v, moduleIndex: i)
        case .pulse: var v = model.modulePulses[i]; v.enabled = enabled; model.setPulse(v, moduleIndex: i)
        case .arpeggiator: var v = model.moduleArpeggiators[i]; v.enabled = enabled; model.setArpeggiator(v, moduleIndex: i)
        default: break
        }
    }
    private func resetModulePage() {
        let i = model.selectedModule
        let catalogSound = model.catalogSound(forModule: i)
        let catalogDefaults = model.timbreDefaults(moduleIndex: i)
        let factory = catalogDefaults ?? BronzeModuleSettings.factory(i)
        switch modulePage {
        case .equalizer: model.setEqualizer(factory.equalizer, moduleIndex: i)
        case .vocoder, .vocoderLibrary: model.editVocoder(i) { vocoder in
            let library = vocoder.carrier == BronzeVocoder.libraryCarrier
            vocoder = BronzeVocoder()
            if library { vocoder.carrier = BronzeVocoder.libraryCarrier }
        }
        case .reverb: model.setReverb(factory.reverb, moduleIndex: i)
        case .delay: model.setDelay(factory.delay, moduleIndex: i)
        case .processor(let kind): var v = model.moduleSoundEffects[i]; v[kind] = (factory.soundEffects ?? BronzeSoundEffects())[kind]; model.setSoundEffects(v, moduleIndex: i)
        case .pulse: model.setPulse(factory.pulse ?? BronzePulse(), moduleIndex: i)
        case .arpeggiator: model.setArpeggiator(factory.arpeggiator ?? BronzeArpeggiator(), moduleIndex: i)
        case .tone: model.setTone(factory.tone ?? BronzeTone(), moduleIndex: i)
        case .general:
            let initial = factory.tone ?? BronzeTone()
            var tone = model.moduleTones[i]
            tone[.cutoff] = initial[.cutoff]
            tone[.gain] = initial[.gain]
            tone.gainLimiterEnabled = initial.gainLimiterEnabled
            model.setTone(tone, moduleIndex: i)
            var performance = model.modulePerformance[i]
            let initialPerformance = factory.performance ?? BronzeModulePerformance.initial(i)
            performance.velocityIgnoreAbove = initialPerformance.velocityIgnoreAbove
            performance.velocityIgnoreBelow = initialPerformance.velocityIgnoreBelow
            model.setPerformance(performance, moduleIndex: i)
        case .envelope:
            var initial = factory.envelope
            if catalogSound?.isDrum == true {
                initial.releaseMs = BronzeEnvelope.maximumReleaseMs
            }
            if let catalogDefaults {
                let module = BronzeModuleSnapshot(performance: model.modulePerformance[i])
                if let performance = catalogDefaults.applying(to: module).performance {
                    model.setPerformance(performance, moduleIndex: i)
                }
                if let tone = catalogDefaults.tone { model.setTone(tone, moduleIndex: i) }
            }
            for p in BronzeNativeAppModel.EnvelopeParameter.allCases {
                let value: Double
                switch p {
                case .attack: value = initial.attackMs / 15000
                case .hold: value = initial.holdMs / 15000
                case .decay: value = initial.decayMs / 25000
                case .release: value = initial.releaseMs / 25000
                case .sustain: value = (initial.sustainDb + 60) / 60
                }
                model.setEnvelopeValue(p, moduleIndex: i, normalized: value)
            }
        case .performance:
            var v = model.modulePerformance[i]; let initial = factory.performance ?? BronzeModulePerformance.initial(i)
            if performanceSection == 1 { v.velocityCurve = initial.velocityCurve; v.velocityMode = initial.velocityMode; v.velocityCeiling = initial.velocityCeiling }
            else if performanceSection == 2 { v.modulationMode = initial.modulationMode; v.modulationRate = initial.modulationRate; v.modulationIntensity = initial.modulationIntensity }
            else if performanceSection == 4 {
                v.noSens = initial.noSens; v.noSensDepth = initial.noSensDepth; v.ampCurve = initial.ampCurve; v.ampMode = initial.ampMode
                v.ampInputs = initial.ampInputs
            }
            else {
                v.glideMs = initial.glideMs
                v.glideSync = initial.glideSync
                v.portamento = initial.portamento
                v.glideVelocityGate = initial.glideVelocityGate
            }
            model.setPerformance(v, moduleIndex: i)
        case .synth: model.resetSynthPreset(synthResetIndex)
        }
    }

    private var envelopeEditor: some View {
        HStack(spacing: 8) {
            ForEach(BronzeNativeAppModel.EnvelopeParameter.allCases.filter {
                model.selectedModule != 7 || $0 != .sustain
            }) { parameter in
                BronzePanel {
                    VStack(spacing: 4) {
                        Text(parameter.rawValue).font(.bronzeUI(12))
                        BronzeSkiaControl(
                            kind: .knob,
                            value: Binding(
                                get: { model.envelopeValue(parameter, moduleIndex: model.selectedModule) },
                                set: {
                                    model.setEnvelopeValue(
                                        parameter,
                                        moduleIndex: model.selectedModule,
                                        normalized: $0
                                    )
                                }
                            ),
                            accessibilityLabel: "\(parameter.rawValue) do módulo \(model.selectedModule + 1)"
                        )
                        .frame(minHeight: 74)
                        Text(model.envelopeValueText(parameter, moduleIndex: model.selectedModule))
                            .font(.bronzeUI(10))
                            .foregroundStyle(Color.bronzeLight)
                    }
                }
            }
        }
    }

    private var organEditor: some View {
        BronzeNativeOrganEditor(model: model)
    }

    private var performancePads: some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 360
            VStack(spacing: compact ? 5 : 8) {
                padsSection(compact: compact)
                    .frame(height: max(compact ? 136 : 168, geometry.size.height * 0.32))
                effectsSection(compact: compact)
                    .frame(maxHeight: .infinity)
            }
        }.onDisappear { model.endEffectTouches() }
            .fullScreenCover(isPresented: $showPadFilter) { Group { BronzePadFilterDialog(model: model) }.bronzePhoneMargins() }
    }

    /// Pads contínuos: coluna com o banco (Pads 1/Pads 2) e o Filter; ao lado as 12 notas em 6x2.
    private func padsSection(compact: Bool) -> some View {
        let tint = BronzePadsLook.bankTint(model.selectedPadBank)
        let gap: CGFloat = compact ? 5 : 8
        return HStack(spacing: compact ? 8 : 12) {
            VStack(alignment: .leading, spacing: gap) {
                BronzeSectionTitle(title: "Pads", tint: tint, size: compact ? 9 : 11)
                ForEach(0..<2, id: \.self) { bank in
                    Button("Pads \(bank + 1)") { model.selectPadBank(bank) }
                        .buttonStyle(BronzeGlassButtonStyle(tint: BronzePadsLook.bankTint(bank), active: model.selectedPadBank == bank,
                                                            size: BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 13), led: true))
                        .accessibilityAddTraits(model.selectedPadBank == bank ? .isSelected : [])
                }
                padFilterButton(compact: compact)
            }.frame(width: compact ? 112 : 150)
            VStack(spacing: gap) {
                ForEach(0..<2, id: \.self) { row in
                    HStack(spacing: gap) {
                        ForEach(0..<6, id: \.self) { column in
                            let index = row * 6 + column
                            Button { model.togglePad(index) } label: {
                                BronzePadKey(note: noteName(index, relative: false), relative: noteName(index, relative: true), tint: tint,
                                             active: model.isPadActive(index),
                                             noteSize: BronzePlayerLayout.performanceButtonFontSize(compact ? 18 : 28),
                                             relativeSize: BronzePlayerLayout.performanceButtonFontSize(compact ? 9 : 13))
                            }.buttonStyle(.plain)
                                .modifier(BronzeLearnOnHold(model: model, target: "note:1:\(model.selectedPadBank):\(index)", tapAction: { model.togglePad(index) }))
                                .accessibilityIdentifier("bronze.pad.\(index)").accessibilityValue(model.isPadActive(index) ? "Tocando" : "Parado")
                        }
                    }
                }
            }
        }
        .padding(compact ? 6 : 10)
        .modifier(BronzeStudioPanel())
    }

    // Low Cut e High Cut dos pads contínuos ficam na tela própria do Filter (verde quando o filtro está ativo).
    private func padFilterButton(compact: Bool) -> some View {
        Color.clear.overlay { BronzeLiveContent(source: model.livePadFilter) { padFilterButton($0, compact: compact) } }
    }

    private func padFilterButton(_ filter: SIMD2<Double>, compact: Bool) -> some View {
        let active = filter.x > 0.001 || filter.y < 0.999
        let tint = active ? Color(bronzeHex: 0x6de23a) : BronzePadsLook.filter
        return Button { showPadFilter = true } label: {
            VStack(spacing: 2) {
                HStack(spacing: 5) {
                    Circle().fill(active ? tint : Color.white.opacity(0.2)).frame(width: 6, height: 6)
                        .shadow(color: active ? tint : .clear, radius: 4)
                    Text("Filter")
                }
                if !compact {
                    Text("\(model.padFilterText(filter.x)) · \(model.padFilterText(filter.y))")
                        .font(.bronzeUI(9)).foregroundStyle(tint.opacity(0.9))
                }
            }
        }
        .buttonStyle(BronzeGlassButtonStyle(tint: tint, active: active, size: BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 13)))
        .accessibilityIdentifier("bronze.pad.filter")
    }

    /// Efeitos: abas dos bancos com a canetinha e os 12 efeitos em 6x2, cada um com o volume em LEDs.
    private func effectsSection(compact: Bool) -> some View {
        let gap: CGFloat = compact ? 5 : 8
        return VStack(spacing: gap) {
            HStack(spacing: gap) {
                if !compact {
                    BronzeSectionTitle(title: "FX", tint: BronzePadsLook.fx).fixedSize().padding(.trailing, 4)
                }
                ForEach(0..<BronzePlayerLayout.fxBankCount, id: \.self) { bank in
                    let selected = bank == model.workspace.fxBank
                    Button(model.workspace.fxBanks[bank].name) { model.selectFXBank(bank) }
                        .buttonStyle(BronzeGlassButtonStyle(tint: BronzePadsLook.fx, active: selected,
                                                            size: BronzePlayerLayout.performanceButtonFontSize(compact ? 9 : 12), led: !compact))
                        .overlay(alignment: .top) { if effectEditMode && selected { BronzeEditBadge().offset(y: -5) } }
                        .bronzeTapHold(tap: { model.selectFXBank(bank) }, hold: {
                            model.endEffectTouches(); model.selectFXBank(bank); effectEditMode.toggle()
                        })
                        .accessibilityAction(named: "Alternar edição de efeitos") { model.selectFXBank(bank); effectEditMode.toggle() }
                }
                Button { model.endEffectTouches(); effectEditMode.toggle() } label: { Image(systemName: "pencil") }
                    .buttonStyle(BronzeGlassButtonStyle(tint: BronzePadsLook.edit, active: effectEditMode, size: 15, filled: true))
                    .frame(width: compact ? 36 : 46)
                    .accessibilityLabel("Editar efeitos").accessibilityValue(effectEditMode ? "Ligado" : "Desligado")
            }.frame(height: compact ? 28 : 40).disabled(model.loadingFXBank || model.importingMedia)
            VStack(spacing: gap) {
                ForEach(0..<2, id: \.self) { row in
                    HStack(spacing: gap) {
                        ForEach(0..<6, id: \.self) { column in
                            let index = row * 6 + column
                            VStack(spacing: compact ? 3 : 5) {
                                effectPad(index, compact: compact)
                                effectVolume(index, compact: compact)
                            }
                        }
                    }
                }
            }.disabled(model.loadingFXBank)
        }
        .padding(compact ? 6 : 10)
        .modifier(BronzeStudioPanel())
    }

    private func effectPad(_ index: Int, compact: Bool) -> some View {
        let pad = model.workspace.fxBanks[model.workspace.fxBank].pads[index]
        let face = BronzeFXPadFace(name: pad.name, color: BronzePresetPalette.colors[pad.color],
                                   level: model.effectLevels[index], pressed: model.effectPressed[index],
                                   fontSize: BronzePlayerLayout.performanceButtonFontSize(compact ? 11 : 16), editing: effectEditMode)
        return Group {
            if effectEditMode {
                // Editing and mapping share the effect's editor, as in the original UI.
                face.bronzeTapHold(tap: { fxTarget = LibraryTarget(id: index) },
                    hold: { fxTarget = LibraryTarget(id: index) })
            } else {
                // Performance: holding a gate pad must never open a mapping window.
                face.overlay(BronzeInstantTouch(press: { model.triggerEffect(index, pressed: true) },
                                                release: { model.triggerEffect(index, pressed: false) }))
                    .accessibilityAction { model.triggerEffect(index, pressed: true); model.triggerEffect(index, pressed: false) }
            }
        }.accessibilityAddTraits(.isButton).accessibilityLabel(pad.name)
            .accessibilityIdentifier("bronze.fx.pad.\(index)")
            .disabled(!effectEditMode && !model.isFXReady(index))
    }

    private func effectVolume(_ index: Int, compact: Bool) -> some View {
        let thick = BronzePlayerLayout.desktopLook && !compact
        let bank = model.workspace.fxBank
        let pad = model.workspace.fxBanks[bank].pads[index]
        return BronzeLEDFader(value: Binding(get: { (model.workspace.fxBanks[model.workspace.fxBank].pads[index].gainDb + 36) / 36 },
                                             set: { model.setEffectPadGain(bank: model.workspace.fxBank, index: index, gain: $0 * 36 - 36) }),
                              tint: BronzePresetPalette.colors[pad.color], text: String(format: "%.0f", pad.gainDb),
                              label: "Volume do efeito \(index + 1)", compact: compact, thick: thick)
            // No Mac o volume é mais grosso (o efeito fica um pouco mais baixo para caber).
            .frame(height: thick ? 34 : compact ? 18 : 24)
            .disabled(model.importingMedia || model.loadingFXBank)
    }

    private var presetGrid: some View {
        VStack(spacing: 7) {
            HStack(spacing: 8) {
                ForEach(0..<BronzePlayerLayout.bankCount, id: \.self) { bank in
                    Button(["A", "B", "C", "D", "E", "F"][bank]) { model.selectPresetBank(bank) }
                        .buttonStyle(BronzeButtonStyle(active: model.presetBank == bank))
                        .overlay { if model.presetBank == bank { BronzePresetHighlight() } }
                }
            }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 5), count: BronzePlayerLayout.columns), spacing: 5) {
                ForEach((model.presetBank * 16)..<(model.presetBank * 16 + BronzePlayerLayout.slotsPerBank), id: \.self) { index in
                    presetButton(index)
                }
            }
            Text("Toque para carregar. Segure para salvar, renomear ou mudar a cor.")
                .font(.bronzeUI(10)).foregroundStyle(.secondary)
        }
        .disabled(model.loadingSoundFontModule != nil || model.updatingEffects)
    }

    private func presetButton(_ index: Int) -> some View {
        let preset: BronzePresetSlot = model.presets[index]
        let number = String(format: "%02d", index % 16 + 1)
        return Button {
            if preset.modules == nil { presetTarget = LibraryTarget(id: index) }
            else { model.recallPreset(index) }
        } label: {
            VStack(spacing: 2) {
                Text(number).font(.bronzeUI(10))
                Text(preset.name).font(.bronzeUI(12)).lineLimit(1)
            }
            .foregroundStyle(model.activePreset == index ? Color.black : Color.white)
            .frame(maxWidth: .infinity, minHeight: 42)
            .background(model.activePreset == index ? BronzePresetPalette.colors[preset.color] : Color(white: 0.38))
            .clipShape(BronzeTheme.buttonShape)
            .overlay { if model.activePreset == index { BronzePresetHighlight() } }
        }
        .buttonStyle(.plain)
        .contextMenu {
            Button("Salvar / Renomear / Cor") { presetTarget = LibraryTarget(id: index) }
        }
    }

    private var loopLibrary: some View { BronzeNativePlaylistLibrary(model: model) }

    private func noteName(_ index: Int, relative: Bool) -> String {
        let names = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
        let relatives = ["Am", "B♭m", "Bm", "Cm", "C♯m", "Dm", "E♭m", "Em", "Fm", "F♯m", "Gm", "A♭m"]
        return relative ? relatives[index] : names[index]
    }
}

struct BronzeNativeDelayEditor: View {
    @Environment(\.bronzeContentSize) private var size
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    @State private var tap = BronzeDelayTap()
    var channel: Binding<BronzeDelay>? = nil
    private var delay: BronzeDelay { channel?.wrappedValue ?? model.moduleDelays[moduleIndex] }
    var body: some View {
        VStack(spacing: 6) {
            HStack(spacing: 5) {
                ForEach(BronzeDelay.divisions.indices, id: \.self) { index in
                    Button(BronzeDelay.divisions[index]) { change { $0.division = index } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: delay.division == index ? .green : .grey, selected: delay.division == index))
                }
                Button("Sync") { change { $0.sync.toggle() } }.buttonStyle(BronzeDeckButtonStyle(palette: delay.sync ? .green : .grey, selected: delay.sync))
            }.frame(height: size.height < 250 ? 30 : 46)
            HStack(spacing: 12) {
                VStack(spacing: 6) {
                    Button("Tap") {
                        if let milliseconds = tap.tap(at: ProcessInfo.processInfo.systemUptime) { change { $0.milliseconds = milliseconds } }
                    }.buttonStyle(BronzeConfigActionStyle(kind: .reset)).disabled(delay.sync)
                    Color.clear.overlay { BronzeLiveContent(source: model.dragTick) { _ in
                        Text(delay.sync ? String(format: "%.0f BPM", model.tempo) : String(format: "%.0f ms", delay.milliseconds))
                    } }
                        .font(.bronzeUI(size.height < 250 ? 16 : 23)).foregroundStyle(Color.bronzeLight)
                        .frame(maxWidth: .infinity).frame(height: size.height < 250 ? 26 : 44)
                        .background(Color(bronzeHex: 0x060d11)).cornerRadius(7)
                }.frame(width: max(80, size.width * 0.29 - 20))
                HStack(spacing: 2) {
                    parameter(.feedback, color: .pink)
                    parameter(.mix, color: .yellow)
                    parameter(.milliseconds, color: .purple)
                }
            }.modifier(BronzeEffectSurface(tint: .clear, fill: 0x642f08))
        }.onChange(of: delay.sync) { _ in tap.reset() }.onDisappear { tap.reset() }
    }
    private func parameter(_ parameter: BronzeDelayParameter, color: Color) -> some View {
        BronzeParameterCard(title: parameter == .milliseconds ? "Delay" : parameter.rawValue,
            text: parameter == .milliseconds && delay.sync ? String(format: "%.0f BPM", model.tempo) : delay.text(parameter, bpm: model.tempo),
            value: Binding(get: { delay.normalized(parameter) }, set: { n in change { $0.setNormalized(parameter, n) } }), tint: color,
            definition: parameter == .milliseconds ? .init("Delay", 1, 2000, 500, .milliseconds) : .init(parameter.rawValue, 0, parameter == .feedback ? 0.95 : 1, 0, .percent))
            .modifier(BronzeConfigLearn(model: model, target: channel != nil ? "" : "delay:\(moduleIndex):\(BronzeDelayParameter.allCases.firstIndex(of: parameter) ?? 0)"))
            .disabled(parameter == .milliseconds && delay.sync)
    }
    private func change(_ edit: (inout BronzeDelay) -> Void) {
        var next = delay; edit(&next)
        if let channel { channel.wrappedValue = next } else { model.setDelay(next, moduleIndex: moduleIndex) }
    }
}

extension BronzeReverb {
    /// Duração de cada IR inteiro (Time 100%), lida uma vez do motor.
    static let impulseSeconds: [Double] = names.indices.map { HookKeysNativeEngine.reverbImpulseSeconds($0) }
    static func timeText(_ reverb: BronzeReverb) -> String {
        let seconds = impulseSeconds.indices.contains(reverb.impulse) ? impulseSeconds[reverb.impulse] : 0
        guard seconds > 0 else { return String(format: "%.0f%%", reverb.decay * 100) }
        return String(format: "%.0f ms", reverb.decay * seconds * 1000)
    }
}

struct BronzeNativeReverbEditor: View {
    @Environment(\.bronzeContentSize) private var size
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    var channel: Binding<BronzeReverb>? = nil
    private var reverb: BronzeReverb { channel?.wrappedValue ?? model.moduleReverbs[moduleIndex] }
    private func learn(_ target: String) -> String { channel == nil ? target : "" }
    var body: some View {
        VStack(spacing: 6) {
            HStack(spacing: 6) {
                ForEach(BronzeReverb.names.indices, id: \.self) { index in
                    Button(BronzeReverb.names[index]) { change { $0.select(index) } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: reverb.impulse == index ? .green : .grey, selected: reverb.impulse == index))
                }
            }.frame(height: size.height < 250 ? 30 : 44)
            VStack(spacing: 4) {
                Text("Convolution").font(.bronzeUI(10)).foregroundStyle(.mint).frame(maxWidth: .infinity, alignment: .trailing)
                HStack(spacing: 2) {
                    BronzeParameterCard(title: "Mix", text: String(format: "%.0f%%", reverb.mix * 100),
                        value: Binding(get: { reverb.mix }, set: { n in change { $0.setMix(n) } }), tint: .green)
                        .modifier(BronzeConfigLearn(model: model, target: learn("reverb:\(moduleIndex):0")))
                    // Time: quanto da cauda do IR fica (10-100%), por ambiente, mostrado em ms.
                    BronzeParameterCard(title: "Time", text: BronzeReverb.timeText(reverb),
                        value: Binding(get: { (reverb.decay - 0.1) / 0.9 }, set: { n in change { $0.setDecay(0.1 + n * 0.9) } }), tint: .green, step: 1.0 / 90)
                        .modifier(BronzeConfigLearn(model: model, target: learn("reverb:\(moduleIndex):1")))
                    if reverb.impulse == BronzeReverb.shimmer {
                        BronzeParameterCard(title: "Mod", text: reverb.mod <= 0 ? "Off" : String(format: "%.0f%%", reverb.mod * 100),
                            value: Binding(get: { reverb.mod }, set: { n in change { $0.setMod(n) } }), tint: .green)
                            .modifier(BronzeConfigLearn(model: model, target: learn("reverb:\(moduleIndex):3")))
                    }
                    BronzeParameterCard(title: "Low Cut", text: BronzeReverb.lowCutText(reverb.lowCut),
                        value: Binding(get: { BronzeReverb.lowCutDefinition.normalized(reverb.lowCut) },
                                       set: { n in change { $0.setLowCut(BronzeReverb.lowCutDefinition.value(n)) } }),
                        tint: .green, definition: BronzeReverb.lowCutDefinition)
                        .modifier(BronzeConfigLearn(model: model, target: learn("reverb:\(moduleIndex):2")))
                }
            }.modifier(BronzeEffectSurface(tint: .blue, fill: 0x1b3769))
        }
    }
    private func change(_ edit: (inout BronzeReverb) -> Void) {
        var next = reverb; edit(&next)
        if let channel { channel.wrappedValue = next } else { model.setReverb(next, moduleIndex: moduleIndex) }
    }
}

/// Filter dos pads contínuos: os dois cartões do modal de knob (Low Cut e High Cut)
/// juntos numa tela própria, que fecha pelo Voltar.
struct BronzePadFilterDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    @StateObject private var low = BronzeKnobFocusState()
    @StateObject private var high = BronzeKnobFocusState()
    var body: some View {
        // Tela própria (fundo do app) com título e Voltar, como a do Organ.
        BronzeNativeModal(title: "Filter · Pads", scrollable: false) {
            HStack(spacing: 18) {
                BronzeKnobFocusCard(state: low)
                BronzeKnobFocusCard(state: high)
            }.padding(12).frame(maxWidth: .infinity, maxHeight: .infinity)
        }.onAppear { configure(low, isLow: true); configure(high, isLow: false) }
    }
    private func configure(_ state: BronzeKnobFocusState, isLow: Bool) {
        let tint = Color(bronzeHex: 0xffb02e)
        state.label = isLow ? "Low Cut" : "High Cut"
        state.tint = tint
        state.step = 0.01
        state.format = { [weak model] value in model?.padFilterText(value) ?? "" }
        state.write = { [weak model] value in model?.setPadFilter(low: isLow, normalized: value) }
        state.close = { dismiss() }
        state.value = isLow ? model.padFilterLow : model.padFilterHigh
        state.text = model.padFilterText(state.value)
    }
}

/// Lateral de Pads + FX (segurar o Keyboard): ocupa o lugar da playlist lateral
/// com as abas Pad 1/Pad 2, os 12 pads contínuos em 6x2, os dois knobs do
/// filtro dos pads, a barra ◀ banco ▶ (giro infinito) e os 12 efeitos em 4x3.
struct BronzePadsFXSidebar: View {
    private struct EffectTarget: Identifiable { let id: Int }
    @ObservedObject var model: BronzeNativeAppModel
    // Canetinha: no modo de edição tocar no efeito abre o editor (nome, cor,
    // arquivo e o mapeamento MIDI), como na página cheia de Pads/Efeitos.
    @State private var editMode = false
    @State private var editTarget: EffectTarget?
    private static let names = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]
    private static let relatives = ["Am", "B♭m", "Bm", "Cm", "C♯m", "Dm", "E♭m", "Em", "Fm", "F♯m", "Gm", "A♭m"]

    var body: some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 560
            let spacing: CGFloat = compact ? 5 : 8
            let tint = BronzePadsLook.bankTint(model.selectedPadBank)
            VStack(spacing: spacing) {
                HStack(spacing: spacing) {
                    ForEach(0..<2, id: \.self) { bank in
                        Button("Pad \(bank + 1)") { model.selectPadBank(bank) }
                            .buttonStyle(BronzeGlassButtonStyle(tint: BronzePadsLook.bankTint(bank), active: model.selectedPadBank == bank,
                                                                size: compact ? 11 : 13, led: true))
                            .accessibilityIdentifier("bronze.sidebar.padBank.\(bank)")
                    }
                }.frame(height: compact ? 32 : 42)
                VStack(spacing: spacing) {
                    ForEach(0..<2, id: \.self) { row in
                        HStack(spacing: spacing) {
                            ForEach(0..<6, id: \.self) { column in pad(row * 6 + column, tint: tint, compact: compact) }
                        }
                    }
                }.frame(height: max(compact ? 84 : 110, geometry.size.height * 0.24))
                HStack(spacing: spacing) {
                    filterKnob(low: true, compact: compact)
                    filterKnob(low: false, compact: compact)
                }.frame(height: compact ? 62 : 86)
                bankBar(compact: compact, spacing: spacing)
                VStack(spacing: spacing) {
                    ForEach(0..<3, id: \.self) { row in
                        HStack(spacing: spacing) {
                            ForEach(0..<4, id: \.self) { column in effect(row * 4 + column, compact: compact) }
                        }
                    }
                }.frame(maxHeight: .infinity).disabled(model.loadingFXBank)
            }.padding(compact ? 6 : 10)
        }.onAppear { model.effectMetersInSidebar = true }
            .onDisappear { model.effectMetersInSidebar = false; model.endEffectTouches() }
            .fullScreenCover(item: $editTarget) { target in Group { BronzeNativeFXEditor(model: model, initialIndex: target.id) }.bronzePhoneMargins() }
    }

    private func stepFXBank(_ delta: Int) {
        let count = BronzePlayerLayout.fxBankCount
        model.selectFXBank(((model.workspace.fxBank + delta) % count + count) % count)
    }

    /// ◀ banco ▶ com a canetinha: o visor mostra o nome do banco e em qual dos bancos você está.
    private func bankBar(compact: Bool, spacing: CGFloat) -> some View {
        let fx = BronzePadsLook.fx
        let count = BronzePlayerLayout.fxBankCount
        return HStack(spacing: spacing) {
            Button { stepFXBank(-1) } label: { Image(systemName: "chevron.left") }
                .buttonStyle(BronzeGlassButtonStyle(size: compact ? 13 : 15)).frame(width: compact ? 34 : 42)
                .accessibilityLabel("Banco de efeitos anterior")
            VStack(spacing: compact ? 2 : 4) {
                HStack(spacing: 6) {
                    Circle().fill(fx).frame(width: 5, height: 5).shadow(color: fx, radius: 3)
                    Text(model.workspace.fxBanks[model.workspace.fxBank].name)
                        .font(.bronzeUI(compact ? 12 : 15)).lineLimit(1).minimumScaleFactor(0.6).foregroundStyle(.white)
                }
                if !compact {
                    HStack(spacing: 4) {
                        ForEach(0..<count, id: \.self) { bank in
                            Circle().fill(bank == model.workspace.fxBank ? fx : Color.white.opacity(0.15)).frame(width: 4, height: 4)
                        }
                    }
                }
            }
            .padding(.horizontal, 6)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(Color.black.opacity(0.55)))
            .overlay(RoundedRectangle(cornerRadius: 10, style: .continuous).stroke(Color.white.opacity(0.08), lineWidth: 1))
            .accessibilityElement(children: .combine)
            .accessibilityIdentifier("bronze.sidebar.fxBank")
            Button { stepFXBank(1) } label: { Image(systemName: "chevron.right") }
                .buttonStyle(BronzeGlassButtonStyle(size: compact ? 13 : 15)).frame(width: compact ? 34 : 42)
                .accessibilityLabel("Próximo banco de efeitos")
            Button { model.endEffectTouches(); editMode.toggle() } label: { Image(systemName: "pencil") }
                .buttonStyle(BronzeGlassButtonStyle(tint: BronzePadsLook.edit, active: editMode, size: compact ? 13 : 15, filled: true))
                .frame(width: compact ? 34 : 42)
                .accessibilityLabel("Editar efeitos").accessibilityValue(editMode ? "Ligado" : "Desligado")
                .accessibilityIdentifier("bronze.sidebar.fxEdit")
        }.frame(height: compact ? 30 : 42).disabled(model.loadingFXBank || model.importingMedia)
    }

    private func pad(_ index: Int, tint: Color, compact: Bool) -> some View {
        Button { model.togglePad(index) } label: {
            BronzePadKey(note: Self.names[index], relative: Self.relatives[index], tint: tint, active: model.isPadActive(index),
                         noteSize: compact ? 15 : 20, relativeSize: compact ? 8 : 10, radius: 9)
        }.buttonStyle(.plain)
            .modifier(BronzeLearnOnHold(model: model, target: "note:1:\(model.selectedPadBank):\(index)", tapAction: { model.togglePad(index) }))
            .accessibilityIdentifier("bronze.sidebar.pad.\(index)").accessibilityValue(model.isPadActive(index) ? "Tocando" : "Parado")
    }

    private func filterKnob(low: Bool, compact: Bool) -> some View {
        Color.clear.overlay {
            BronzeLiveContent(source: model.livePadFilter) { filterKnob(low: low, value: low ? $0.x : $0.y, compact: compact) }
        }
        .modifier(BronzeEncoderTile())
        .modifier(BronzeConfigLearn(model: model, target: low ? "padLow" : "padHigh"))
        .accessibilityIdentifier(low ? "bronze.sidebar.lowCut" : "bronze.sidebar.highCut")
    }

    private func filterKnob(low: Bool, value: Double, compact: Bool) -> some View {
        let tint = BronzePadsLook.filter
        let dial: CGFloat = compact ? 46 : 66
        return HStack(spacing: compact ? 6 : 10) {
            BronzeEncoder(value: Binding(get: { value }, set: { model.setPadFilter(low: low, normalized: $0) }),
                          tint: tint, label: low ? "Low Cut" : "High Cut", text: model.padFilterText(value), showsText: false)
                .frame(width: dial, height: dial)
            VStack(alignment: .leading, spacing: 2) {
                Text((low ? "Low Cut" : "High Cut").uppercased()).font(.bronzeUI(compact ? 8 : 10)).tracking(1.2)
                    .foregroundStyle(.white.opacity(0.6))
                Text(model.padFilterText(value)).font(.bronzeUI(compact ? 12 : 16)).monospacedDigit().foregroundStyle(tint)
            }.lineLimit(1).minimumScaleFactor(0.7)
            Spacer(minLength: 0)
        }
        .padding(.horizontal, compact ? 6 : 10)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private func effect(_ index: Int, compact: Bool) -> some View {
        let pad = model.workspace.fxBanks[model.workspace.fxBank].pads[index]
        let face = BronzeFXPadFace(name: pad.name, color: BronzePresetPalette.colors[pad.color],
                                   level: model.effectLevels[index], pressed: model.effectPressed[index],
                                   fontSize: compact ? 10 : 13, editing: editMode)
            .contentShape(Rectangle())
        return Group {
            if editMode {
                face.bronzeTapHold(tap: { editTarget = EffectTarget(id: index) }, hold: { editTarget = EffectTarget(id: index) })
            } else {
                face.overlay(BronzeInstantTouch(press: { model.triggerEffect(index, pressed: true) },
                                                release: { model.triggerEffect(index, pressed: false) }))
                    .accessibilityAction { model.triggerEffect(index, pressed: true); model.triggerEffect(index, pressed: false) }
            }
        }.accessibilityAddTraits(.isButton).accessibilityLabel(pad.name)
            .accessibilityIdentifier("bronze.sidebar.fx.\(index)")
            .disabled(!editMode && !model.isFXReady(index))
    }
}

// MARK: - Pads e Efeitos: peças do visual de estúdio

enum BronzePadsLook {
    /// Pads 1 em âmbar, Pads 2 em violeta.
    static func bankTint(_ bank: Int) -> Color { Color(bronzeHex: bank == 0 ? 0xffb45c : 0xb18cff) }
    static let filter = Color(bronzeHex: 0xffb02e)
    static let edit = Color(bronzeHex: 0xffd60a)
    static let fx = Color(bronzeHex: 0x5ee8c0)
}

/// Pad contínuo: vidro escuro com a nota grande e a relativa menor; tocando, acende na cor do banco e pulsa.
struct BronzePadKey: View {
    let note: String
    let relative: String
    let tint: Color
    let active: Bool
    var noteSize: CGFloat = 28
    var relativeSize: CGFloat = 13
    var radius: CGFloat = 12
    var body: some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        VStack(spacing: 1) {
            Text(note).font(.bronzeUI(noteSize)).foregroundStyle(.white.opacity(active ? 1 : 0.9))
            Text(relative).font(.bronzeUI(relativeSize)).foregroundStyle(active ? Color.white.opacity(0.85) : tint.opacity(0.85))
        }
        .lineLimit(1).minimumScaleFactor(0.6)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .overlay(alignment: .bottom) {
            Capsule().fill(active ? tint : Color.white.opacity(0.1))
                .frame(height: 3).padding(.horizontal, radius).padding(.bottom, radius * 0.5)
                .shadow(color: active ? tint : .clear, radius: 5)
        }
        .background {
            ZStack {
                shape.fill(LinearGradient(colors: [Color.white.opacity(0.07), Color.white.opacity(0.02)], startPoint: .top, endPoint: .bottom))
                if active { BronzePadGlow(tint: tint) }
            }
        }
        .clipShape(shape)
        .overlay(shape.stroke(active ? tint.opacity(0.85) : Color.white.opacity(0.08), lineWidth: active ? 1.5 : 1))
        .shadow(color: active ? tint.opacity(0.45) : .clear, radius: 8)
        .contentShape(shape)
    }
}

/// Brilho do pad que está tocando: respira devagar enquanto o pad soa.
private struct BronzePadGlow: View {
    let tint: Color
    @State private var bright = false
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    var body: some View {
        LinearGradient(colors: [tint.opacity(0.55), tint.opacity(0.16)], startPoint: .top, endPoint: .bottom)
            .opacity(bright ? 1 : 0.55)
            .onAppear {
                guard !reduceMotion else { bright = true; return }
                withAnimation(.easeInOut(duration: 1.4).repeatForever(autoreverses: true)) { bright = true }
            }
            .allowsHitTesting(false)
    }
}

/// Botão de efeito: a própria cor em vidro, nome em preto; tocando, acende com a cor cheia (BronzeEffectLight).
struct BronzeFXPadFace: View {
    let name: String
    let color: Color
    let level: BronzeLiveValue<Double>
    let pressed: BronzeLiveValue<Bool>
    var fontSize: CGFloat = 16
    var editing = false
    var body: some View {
        let shape = BronzeTheme.buttonShape
        Text(name).font(.bronzeUI(fontSize)).lineLimit(2)
            .multilineTextAlignment(.center).minimumScaleFactor(0.75)
            .padding(.horizontal, 4)
            .foregroundStyle(.black)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background {
                ZStack {
                    LinearGradient(colors: [color.opacity(0.82), color.opacity(0.42)], startPoint: .top, endPoint: .bottom)
                    LinearGradient(colors: [Color.white.opacity(0.22), Color.white.opacity(0)], startPoint: .top, endPoint: .center)
                    BronzeEffectLight(level: level, pressed: pressed, color: color)
                }
            }
            .clipShape(shape)
            .overlay(shape.stroke(color.opacity(0.75), lineWidth: 1).allowsHitTesting(false))
            .overlay(alignment: .top) { if editing { BronzeEditBadge().offset(y: 3) } }
    }
}

struct BronzeEditBadge: View {
    var body: some View {
        HStack(spacing: 3) {
            Image(systemName: "pencil").font(.system(size: 7, weight: .bold))
            Text("EDIT").font(.bronzeUI(8))
        }
        .foregroundStyle(Color(bronzeHex: 0x2a1800))
        .padding(.horizontal, 6).padding(.vertical, 1.5)
        .background(Capsule().fill(BronzePadsLook.edit))
        .shadow(color: BronzePadsLook.edit.opacity(0.6), radius: 4)
        .allowsHitTesting(false)
    }
}

/// Volume em LEDs na cor do efeito: arrastar para os lados ajusta a partir de onde está (sem pular no toque).
struct BronzeLEDFader: View {
    @Binding var value: Double
    let tint: Color
    let text: String
    let label: String
    var compact = false
    /// Mac: barra de LEDs mais alta e mais larga, com o valor maior.
    var thick = false
    @Environment(\.isEnabled) private var enabled
    @State private var start: Double?
    /// Posição desenhada durante o arraste (a tela inteira só é avisada algumas vezes por segundo).
    @State private var live: Double?
    @GestureState private var touching = false
    private func finishDrag() {
        live = nil
        if start != nil { start = nil; BronzeInteraction.end() }
    }
    var body: some View {
        HStack(spacing: 4) {
            GeometryReader { g in
                let count = max(6, Int(g.size.width / (thick ? 8 : compact ? 5 : 6)))
                let lit = Int((min(1, max(0, live ?? value)) * Double(count)).rounded())
                HStack(spacing: thick ? 2.5 : compact ? 1.5 : 2) {
                    ForEach(0..<count, id: \.self) { segment in
                        RoundedRectangle(cornerRadius: thick ? 2 : 1.5).fill(segment < lit ? tint : Color.white.opacity(0.09))
                    }
                }
                .frame(height: thick ? 16 : compact ? 6 : 8)
                .shadow(color: tint.opacity(0.45), radius: 3)
                .frame(width: g.size.width, height: g.size.height)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 3).updating($touching) { _, active, _ in active = true }.onChanged { gesture in
                    guard enabled else { return }
                    if start == nil { start = value; BronzeInteraction.begin() }
                    let next = min(1, max(0, (start ?? value) + gesture.translation.width / max(1, g.size.width)))
                    live = next
                    value = next
                }.onEnded { _ in finishDrag() })
                .onChange(of: touching) { active in if !active { finishDrag() } }
            }
            Text(text).font(.bronzeUI(thick ? 13 : compact ? 8 : 10)).monospacedDigit().foregroundStyle(tint)
                .frame(width: thick ? 30 : compact ? 20 : 24, alignment: .trailing)
        }
        .opacity(enabled ? 1 : 0.45)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(label).accessibilityValue(text)
        .accessibilityAdjustableAction { direction in
            value = min(1, max(0, value + (direction == .increment ? 1.0 / 36 : -1.0 / 36)))
        }
    }
}

struct BronzeNativeValueKnob: View {
    let definition: BronzeProcessorParameter
    @Binding var value: Double
    var body: some View {
        BronzePanel {
            VStack(spacing: 4) {
                Text(definition.name).font(.bronzeUI(16))
                BronzeDial(value: Binding(get: { definition.normalized(value) }, set: { value = definition.value($0) }),
                    label: definition.name, definition: definition).modifier(BronzeParameterDialSize())
                Text(definition.text(value)).font(.bronzeUI(14))
            }.frame(minWidth: 94)
        }
    }
}

struct BronzeNativeToneEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    @State private var tab = 0
    private var tone: BronzeTone { model.moduleTones[moduleIndex] }
    private let curves = [[0,16,44,84,127], [0,32,64,96,127], [0,52,84,108,127]]
    private var velocityMode: Int { tone.velocityMode ?? curves.firstIndex(of: tone.velocity) ?? (Set(tone.velocity).count == 1 ? 3 : 4) }
    var body: some View {
        VStack(spacing: 6) {
            HStack(spacing: 5) {
                Button("Velocity") { tab = 0 }.buttonStyle(BronzeConfigTabStyle(palette: .purple, selected: tab == 0))
                Button("Env-Filter") { tab = 1 }.buttonStyle(BronzeConfigTabStyle(palette: .cyan, selected: tab == 1))
            }.frame(height: 28)
            if tab == 1 {
                HStack(spacing: 4) {
                    ForEach(0..<4, id: \.self) { type in
                        Button(["Lowpass 2", "Lowpass 4", "Highpass 2", "Highpass 4"][type]) { edit { $0.type = type } }
                            .buttonStyle(BronzeDeckButtonStyle(palette: tone.type == type ? .green : .grey, selected: tone.type == type))
                    }
                    Button(tone.envelopeEnabled ? "ON" : "OFF") { edit { $0.envelopeEnabled.toggle() } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: tone.envelopeEnabled ? .green : .red))
                }.frame(height: 28)
                HStack(spacing: 3) {
                    parameter(.cutoff, tint: .cyan)
                    ForEach([BronzeToneParameter.attack, .decay, .sustain, .release, .depth]) { parameter in
                        self.parameter(parameter, tint: .purple)
                    }
                }
            } else {
                HStack(spacing: 5) {
                    ForEach(0..<5, id: \.self) { mode in
                        Button(["Soft", "Middle", "Hard", "Fixed", "User"][mode]) {
                            edit {
                                $0.velocityMode = mode
                                $0.velocity = mode < 3 ? curves[mode] : mode == 3 ? Array(repeating: $0.velocityFixedValue ?? 127, count: 5) : $0.velocityUserCurve ?? [0,32,64,96,127]
                                $0.velocityInputs = mode == 4 ? $0.velocityUserInputs : nil
                            }
                        }.buttonStyle(BronzeDeckButtonStyle(palette: .purple, selected: velocityMode == mode))
                    }
                }.frame(height: 30)
                HStack(spacing: 8) {
                    BronzeVelocityCurveGraph(points: tone.velocity, inputs: tone.velocityInputs ?? BronzeVelocityInputs.grid, label: "Velocity do filtro") { index, input, value in
                        // Fixed: arrastar qualquer ponto move a linha inteira, sem sair do Fixed.
                        if velocityMode == 3 {
                            edit { $0.velocityFixedValue = value; $0.velocity = Array(repeating: value, count: 5); $0.velocityInputs = nil }
                            return
                        }
                        edit {
                            $0.velocity[index] = value; $0.velocityMode = 4; $0.velocityUserCurve = $0.velocity
                            if let input { $0.velocityInputs = BronzeVelocityInputs.moving($0.velocityInputs, point: index, to: input) }
                            $0.velocityUserInputs = $0.velocityInputs
                        }
                    }
                    VStack(spacing: 5) {
                        let definition = BronzeToneParameter.cutoff.definition
                        BronzeParameterCard(title: "Cutoff", text: definition.text(tone.velocityCutoffHz ?? 100), value: Binding(
                            get: { definition.normalized(tone.velocityCutoffHz ?? 100) },
                            set: { n in edit { $0.velocityCutoffHz = definition.value(n); $0.velocityEnabled = $0.velocityEnabled ?? true } }), tint: .cyan, definition: definition)
                        Button((tone.velocityEnabled ?? true) ? "ON" : "OFF") { edit { $0.velocityEnabled = !($0.velocityEnabled ?? true) } }
                            .buttonStyle(BronzeDeckButtonStyle(palette: (tone.velocityEnabled ?? true) ? .green : .red)).frame(height: 30)
                    }.frame(maxWidth: 150)
                }
                if velocityMode == 3 {
                    HStack {
                        Text("Fixed: \(tone.velocity[0])")
                        Slider(value: Binding(get: { Double(tone.velocity[0]) }, set: { n in edit { $0.velocityFixedValue = Int(n); $0.velocity = Array(repeating: Int(n), count: 5) } }), in: 0...127, step: 1)
                    }.frame(height: 28)
                }
            }
        }.modifier(BronzeEffectSurface(tint: .cyan, fill: 0x12343d))
    }
    private func parameter(_ parameter: BronzeToneParameter, tint: Color) -> some View {
        let definition = parameter.definition
        return BronzeParameterCard(title: parameter.rawValue, text: definition.text(tone[parameter]), value: Binding(
            get: { definition.normalized(tone[parameter]) }, set: { n in edit { $0[parameter] = definition.value(n) } }), tint: tint, definition: definition)
            .modifier(BronzeConfigLearn(model: model, target: "tone:\(moduleIndex):\(parameter.index)"))
    }
    private func edit(_ change: (inout BronzeTone) -> Void) {
        var next = tone; change(&next); model.setTone(next, moduleIndex: moduleIndex)
    }
}

struct BronzeVelocityCurveGraph: View {
    let points: [Int]
    let inputs: [Int]
    let label: String
    // (ponto, posição nova ou nil, altura nova): no modo User o ponto anda livre.
    let change: (Int, Int?, Int) -> Void
    var body: some View {
        GeometryReader { geometry in
            let width = max(1, geometry.size.width - 28)
            let height = max(1, geometry.size.height - 28)
            ZStack(alignment: .topLeading) {
                Canvas { context, _ in
                    var grid = Path()
                    for i in 0...4 {
                        let x = 14 + width * CGFloat(i) / 4
                        let y = 14 + height * CGFloat(i) / 4
                        grid.move(to: CGPoint(x: x, y: 14)); grid.addLine(to: CGPoint(x: x, y: height + 14))
                        grid.move(to: CGPoint(x: 14, y: y)); grid.addLine(to: CGPoint(x: width + 14, y: y))
                    }
                    context.stroke(grid, with: .color(.white.opacity(0.15)), lineWidth: 1)
                    var curve = Path()
                    for i in 0..<5 {
                        let p = CGPoint(x: 14 + width * CGFloat(inputs[i]) / 127, y: 14 + height * (1 - Double(points[i]) / 127))
                        if i == 0 { curve.move(to: p) } else { curve.addLine(to: p) }
                    }
                    context.stroke(curve, with: .color(.purple), lineWidth: 3)
                }.allowsHitTesting(false)
                ForEach(0..<5, id: \.self) { index in
                    Circle().fill(Color.purple).overlay(Circle().stroke(.white, lineWidth: 2)).frame(width: 20, height: 20)
                        .position(x: 14 + width * CGFloat(inputs[index]) / 127, y: 14 + height * (1 - Double(points[index]) / 127))
                        .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .named("filterVelocityGraph")).onChanged { gesture in
                            let value = min(127, max(0, Int((127 * (1 - (gesture.location.y - 14) / height)).rounded())))
                            change(index, Int((127 * (gesture.location.x - 14) / width).rounded()), value)
                        })
                        .accessibilityLabel("\(label), ponto \(index + 1)").accessibilityValue("\(points[index])")
                        .accessibilityAdjustableAction { direction in change(index, nil, min(127, max(0, points[index] + (direction == .increment ? 1 : -1)))) }
                }
            }.coordinateSpace(name: "filterVelocityGraph").background(Color.black.opacity(0.4)).cornerRadius(6)
        }
    }
}

struct BronzeNativePerformanceEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    let section: Int
    private var config: BronzeModulePerformance { model.modulePerformance[moduleIndex] }
    var body: some View {
        if section == 1 {
            BronzeNativeVelocityEditor(model: model, moduleIndex: moduleIndex)
        } else if section == 4 {
            BronzeNativeVelocityEditor(model: model, moduleIndex: moduleIndex, amp: true)
        } else {
            HStack(spacing: 14) {
            if section == 3 {
                VStack(spacing: 8) {
                    HStack(spacing: 8) {
                        Button(config.glideVelocityGate ? "ON" : "OFF") { edit { $0.glideVelocityGate.toggle() } }
                            .buttonStyle(BronzeDeckButtonStyle(palette: config.glideVelocityGate ? .green : .red))
                        Button("Inverter") { edit { $0.glideVelocityInverted.toggle() } }
                            .buttonStyle(BronzeDeckButtonStyle(palette: config.glideVelocityInverted ? .green : .grey, selected: config.glideVelocityInverted))
                    }.frame(height: 32)
                    GeometryReader { g in
                        let split = g.size.width * Double(config.glideVelocityThreshold) / 127
                        HStack(spacing: 0) {
                            Rectangle().fill(config.glideVelocityInverted ? Color.red.opacity(0.7) : Color.green.opacity(0.7)).frame(width: split)
                            Rectangle().fill(config.glideVelocityInverted ? Color.green.opacity(0.7) : Color.red.opacity(0.7))
                        }.overlay(Rectangle().fill(.white).frame(width: 2).offset(x: split), alignment: .leading)
                    }.frame(maxHeight: .infinity).cornerRadius(6).opacity(config.glideVelocityGate ? 1 : 0.4)
                    HStack { Text("0"); Spacer(); Text("127") }.font(.bronzeUI(10))
                    HStack(spacing: 10) {
                        Text("Limite de velocity").font(.bronzeUI(12))
                        Slider(value: Binding(get: { Double(config.glideVelocityThreshold) }, set: { n in edit { $0.glideVelocityThreshold = Int(n) } }), in: 0...127, step: 1).tint(.orange)
                        Text("\(config.glideVelocityThreshold)").font(.bronzeUI(16)).frame(width: 32)
                    }
                    Text(!config.glideVelocityGate ? "Desligado: o Glide atua em todas as notas." : config.glideVelocityInverted ? "Notas com velocity abaixo de \(config.glideVelocityThreshold) tocam sem Glide." : "Notas com velocity \(config.glideVelocityThreshold) ou mais tocam sem Glide.")
                        .font(.bronzeUI(11)).lineLimit(2)
                }.modifier(BronzeEffectSurface(tint: .cyan, fill: 0x12343d))
                    } else {
                        Menu(["User", "LFO", "Tremolo", "Pan", "Wheel Rotary"][config.modulationMode]) {
                            ForEach(moduleIndex == 6 ? [4, 2, 3] : [0, 1, 2, 3], id: \.self) { mode in
                                Button(["User", "LFO", "Tremolo", "Pan", "Wheel Rotary"][mode]) { edit { $0.modulationMode = mode } }
                            }
                        }
                        BronzeNativeValueKnob(definition: .init("Rate", 0.1, 20, 6.85, .hertz),
                            value: Binding(get: { config.modulationRate }, set: { value in edit { $0.modulationRate = value } })).modifier(BronzeConfigLearn(model: model, target: "performance:\(moduleIndex):modRate"))
                        BronzeNativeValueKnob(definition: .init("Intensity", 0, 1, 1, .percent),
                            value: Binding(get: { config.modulationIntensity }, set: { value in edit { $0.modulationIntensity = value } })).modifier(BronzeConfigLearn(model: model, target: "performance:\(moduleIndex):modDepth"))
                    }
            }.padding(8)
        }
    }
    private func integer(_ key: WritableKeyPath<BronzeModulePerformance, Int>) -> Binding<Int> {
        Binding(get: { config[keyPath: key] }, set: { value in edit { $0[keyPath: key] = value } })
    }
    private func edit(_ change: (inout BronzeModulePerformance) -> Void) {
        var next = config; change(&next); model.setPerformance(next, moduleIndex: moduleIndex)
    }
}

struct BronzeNativeVelocityEditor: View {
    @Environment(\.bronzeContentSize) private var size
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    // amp: a tela do Amp, a curva do amplificador e a % dele.
    var amp = false
    private var config: BronzeModulePerformance { model.modulePerformance[moduleIndex] }
    private let curves = [[0,16,44,84,127], [0,32,64,96,127], [0,52,84,108,127]]
    private struct Fields {
        let curve: WritableKeyPath<BronzeModulePerformance, [Int]>
        let mode: WritableKeyPath<BronzeModulePerformance, Int?>
        let userCurve: WritableKeyPath<BronzeModulePerformance, [Int]?>
        let fixed: WritableKeyPath<BronzeModulePerformance, Int?>
        let inputs: WritableKeyPath<BronzeModulePerformance, [Int]?>
        let userInputs: WritableKeyPath<BronzeModulePerformance, [Int]?>
    }
    private var fields: Fields {
        amp ? Fields(curve: \.ampCurveValues, mode: \.ampMode, userCurve: \.ampUserCurve, fixed: \.ampFixedValue, inputs: \.ampInputs, userInputs: \.ampUserInputs)
            : Fields(curve: \.velocityCurve, mode: \.velocityMode, userCurve: \.velocityUserCurve, fixed: \.velocityFixedValue, inputs: \.velocityInputs, userInputs: \.velocityUserInputs)
    }
    private static let modeNames = ["Soft", "Middle", "Hard", "Fixed", "User", "Global"]
    /// Velocity em Global: a tela mostra e edita a curva Global (a mesma em todos os módulos em Global).
    private var global: Bool { !amp && config.velocityMode == BronzeModulePerformance.globalVelocityMode }
    private var points: [Int] { global ? model.globalVelocity.curve : config[keyPath: fields.curve] }
    private var curveInputs: [Int] {
        global ? model.globalVelocity.inputs ?? BronzeVelocityInputs.grid : config[keyPath: fields.inputs] ?? BronzeVelocityInputs.grid
    }
    private var tint: Color { amp ? .yellow : .purple }
    private var mode: Int { config[keyPath: fields.mode] ?? curves.firstIndex(of: points) ?? (Set(points).count == 1 ? 3 : 4) }
    var body: some View {
        VStack(spacing: 5) {
            HStack(spacing: 5) {
                // Velocity: Global à direita do Fixed. O Amp continua com os cinco modos.
                ForEach(amp ? [0, 1, 2, 3, 4] : [0, 1, 2, 3, BronzeModulePerformance.globalVelocityMode, 4], id: \.self) { index in
                    Button(Self.modeNames[index]) { select(index) }
                        .buttonStyle(BronzeDeckButtonStyle(palette: amp ? .yellow : .purple, selected: mode == index))
                        .accessibilityIdentifier("bronze.\(amp ? "amp" : "velocity").mode.\(Self.modeNames[index].lowercased())")
                }
            }.frame(height: 30)
            HStack(spacing: 8) {
                GeometryReader { geometry in
                    let width = max(1, geometry.size.width - 28)
                    let height = max(1, geometry.size.height - 28)
                    let inputs = curveInputs
                    ZStack(alignment: .topLeading) {
                        Canvas { context, _ in
                            var grid = Path()
                            for i in 0...4 {
                                let x = 14 + width * CGFloat(i) / 4
                                let y = 14 + height * CGFloat(i) / 4
                                grid.move(to: CGPoint(x: x, y: 14)); grid.addLine(to: CGPoint(x: x, y: height + 14))
                                grid.move(to: CGPoint(x: 14, y: y)); grid.addLine(to: CGPoint(x: width + 14, y: y))
                            }
                            context.stroke(grid, with: .color(.white.opacity(0.15)), lineWidth: 1)
                            var curve = Path()
                            for i in 0..<5 {
                                let point = CGPoint(x: 14 + width * CGFloat(inputs[i]) / 127, y: 14 + height * (1 - Double(points[i]) / 127))
                                if i == 0 { curve.move(to: point) } else { curve.addLine(to: point) }
                            }
                            context.stroke(curve, with: .color(tint), lineWidth: 3)
                            if !amp {
                                let ceiling = 14 + height * (1 - Double(config.velocityCeiling) / 127)
                                var limit = Path(); limit.move(to: CGPoint(x: 14, y: ceiling)); limit.addLine(to: CGPoint(x: width + 14, y: ceiling))
                                context.stroke(limit, with: .color(.orange), style: StrokeStyle(lineWidth: 1, dash: [5, 4]))
                            }
                        }.allowsHitTesting(false)
                        ForEach(0..<5, id: \.self) { index in
                            Circle().fill(tint).overlay(Circle().stroke(.white, lineWidth: 2)).frame(width: 20, height: 20)
                                .position(x: 14 + width * CGFloat(inputs[index]) / 127, y: 14 + height * (1 - Double(points[index]) / 127))
                                // Modo User: o ponto anda livre (vertical e horizontal), sem cruzar os vizinhos.
                                .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .named("velocityGraph")).onChanged { gesture in
                                    let value = Int((127 * (1 - (gesture.location.y - 14) / height)).rounded())
                                    let input = Int((127 * (gesture.location.x - 14) / width).rounded())
                                    let f = fields
                                    // Fixed: arrastar qualquer ponto move a linha inteira, sem sair do Fixed.
                                    if mode == 3 {
                                        let level = min(127, max(0, value))
                                        edit { $0[keyPath: f.fixed] = level; $0[keyPath: f.curve] = Array(repeating: level, count: 5); $0[keyPath: f.inputs] = nil }
                                        return
                                    }
                                    // Global: o ponto anda como no User, mas muda a curva de todos os módulos em Global.
                                    if global {
                                        var next = model.globalVelocity
                                        next.curve[index] = min(127, max(0, value))
                                        next.inputs = BronzeVelocityInputs.moving(next.inputs, point: index, to: input)
                                        model.setGlobalVelocity(next)
                                        return
                                    }
                                    edit {
                                        $0[keyPath: f.curve][index] = min(127, max(0, value)); $0[keyPath: f.mode] = 4
                                        $0[keyPath: f.userCurve] = $0[keyPath: f.curve]
                                        $0[keyPath: f.inputs] = BronzeVelocityInputs.moving($0[keyPath: f.inputs], point: index, to: input)
                                        $0[keyPath: f.userInputs] = $0[keyPath: f.inputs]
                                    }
                                })
                                .accessibilityLabel("\(amp ? "Amplificador" : "Velocity") ponto \(index + 1)")
                                .accessibilityValue("\(points[index])")
                                .accessibilityAdjustableAction { direction in
                                    let f = fields
                                    if mode == 3 {
                                        let level = min(127, max(0, points[index] + (direction == .increment ? 1 : -1)))
                                        edit { $0[keyPath: f.fixed] = level; $0[keyPath: f.curve] = Array(repeating: level, count: 5) }
                                        return
                                    }
                                    if global {
                                        var next = model.globalVelocity
                                        next.curve[index] = min(127, max(0, next.curve[index] + (direction == .increment ? 1 : -1)))
                                        model.setGlobalVelocity(next)
                                        return
                                    }
                                    edit {
                                        $0[keyPath: f.curve][index] = min(127, max(0, $0[keyPath: f.curve][index] + (direction == .increment ? 1 : -1)))
                                        $0[keyPath: f.mode] = 4; $0[keyPath: f.userCurve] = $0[keyPath: f.curve]
                                    }
                                }
                        }
                    }.coordinateSpace(name: "velocityGraph").background(Color.black.opacity(0.4)).cornerRadius(6)
                }.accessibilityIdentifier(amp ? "bronze.amp.graph" : "bronze.velocity.graph")
                if amp {
                    // % do amplificador: quanto o velocity muda o volume com o No Sens desligado.
                    VStack(spacing: 6) {
                        Text("Amplificador").font(.bronzeUI(12))
                        Slider(value: Binding(get: { Double(config.velocityDepth) },
                                              set: { value in edit { $0.setVelocityDepth(Int(value.rounded())) } }),
                               in: 0...100, step: 1).tint(.yellow)
                        Text("\(config.velocityDepth)%").font(.bronzeUI(16))
                        Text(config.velocityDepth == 0 ? "Volume igual em qualquer toque" : "Volume segue o velocity").font(.bronzeUI(9))
                            .foregroundStyle(.secondary).multilineTextAlignment(.center)
                    }.frame(width: size.width * 0.18).accessibilityIdentifier("bronze.amp.depth")
                } else {
                    VStack(spacing: 6) {
                        Text("Limitador").font(.bronzeUI(12))
                        Slider(value: Binding(get: { Double(config.velocityCeiling) }, set: { value in edit { $0.velocityCeiling = Int(value) } }), in: 1...127, step: 1)
                        Text("\(config.velocityCeiling)").font(.bronzeUI(16))
                    }.frame(width: size.width * 0.18)
                }
            }.frame(height: max(90, size.height - (mode == 3 ? 75 : global ? 63 : 40)))
            if global {
                // Quem usa a curva Global agora.
                let users = BronzePlayerLayout.moduleIDs
                    .filter { model.modulePerformance[$0].velocityMode == BronzeModulePerformance.globalVelocityMode }
                    .map { "\(BronzePlayerLayout.moduleNumber($0))" }
                Text("Global: a mesma curva \(users.count == 1 ? "no módulo" : "nos módulos") \(users.joined(separator: ", "))")
                    .font(.bronzeUI(10)).foregroundStyle(.secondary).lineLimit(1).minimumScaleFactor(0.7)
                    .frame(height: 18)
                    .accessibilityIdentifier("bronze.velocity.global.modules")
            }
            if mode == 3 {
                HStack {
                    Text("Fixed: \(points[0])")
                    Slider(value: Binding(get: { Double(points[0]) }, set: { value in
                        let f = fields
                        edit { $0[keyPath: f.fixed] = Int(value); $0[keyPath: f.curve] = Array(repeating: Int(value), count: 5) }
                    }), in: 0...127, step: 1)
                }.frame(height: 30)
            }
        }
    }
    private func select(_ index: Int) {
        let f = fields
        if !amp && index == BronzeModulePerformance.globalVelocityMode {
            // Primeira vez: a curva Global nasce da curva User deste módulo (ou da linear).
            if model.workspace.globalVelocity == nil {
                model.setGlobalVelocity(BronzeGlobalVelocityCurve(curve: mode == 4 ? points : config.velocityUserCurve ?? [0, 32, 64, 96, 127],
                                                                  inputs: mode == 4 ? config.velocityInputs : config.velocityUserInputs))
            }
            let global = model.globalVelocity
            edit { $0.velocityMode = BronzeModulePerformance.globalVelocityMode; $0 = $0.resolvingGlobalVelocity(global) }
            return
        }
        edit {
            $0[keyPath: f.mode] = index
            if index < 3 { $0[keyPath: f.curve] = curves[index] }
            else if index == 3 { $0[keyPath: f.curve] = Array(repeating: $0[keyPath: f.fixed] ?? 100, count: 5) }
            else { $0[keyPath: f.curve] = $0[keyPath: f.userCurve] ?? [0,32,64,96,127] }
            // Os pontos livres valem só no User; os outros modos usam a grade.
            $0[keyPath: f.inputs] = index == 4 ? $0[keyPath: f.userInputs] : nil
        }
    }
    private func edit(_ change: (inout BronzeModulePerformance) -> Void) {
        var next = config; change(&next); model.setPerformance(next, moduleIndex: moduleIndex)
    }
}

struct BronzeNativeArpeggiatorEditor: View {
    @Environment(\.bronzeContentSize) private var size
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    private var arp: BronzeArpeggiator { model.moduleArpeggiators[moduleIndex] }
    var body: some View {
        VStack(spacing: 4) {
            HStack(spacing: 3) {
                ForEach(0..<5, id: \.self) { mode in
                    Button(["Up", "Down", "Up/Down", "Ordem", "Random"][mode]) { edit { $0.mode = mode } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: arp.mode == mode ? .green : .dark, selected: arp.mode == mode, size: BronzePlayerLayout.performanceButtonFontSize(10)))
                }
            }.frame(height: BronzePlayerLayout.desktopLook ? max(40, size.height * 0.12) : size.height < 240 ? 24 : 36)
            if arp.sync {
                VStack(spacing: 3) {
                    ForEach(0..<2, id: \.self) { row in
                        HStack(spacing: 3) {
                            ForEach(0..<4, id: \.self) { column in
                                let division = row * 4 + column
                                Button(BronzePulse.divisions[division]) { edit { $0.division = division } }
                                    .buttonStyle(BronzeDeckButtonStyle(palette: arp.division == division ? .green : .dark, selected: arp.division == division, size: BronzePlayerLayout.performanceButtonFontSize(10)))
                            }
                        }
                    }
                }.frame(height: BronzePlayerLayout.desktopLook ? max(84, size.height * 0.26) : size.height < 240 ? 44 : 72)
                    .contextMenu { Button("Rate livre") { edit { $0.sync = false } } }
            } else {
                HStack {
                    BronzeParameterCard(title: "Rate", text: String(format: "%.0f ms", arp.rateMs), value: Binding(get: { (arp.rateMs - 20) / 1980 }, set: { n in edit { $0.rateMs = 20 + n * 1980 } }), tint: .pink, step: 1.0 / 1980).modifier(BronzeConfigLearn(model: model, target: "arp:\(moduleIndex):rate"))
                    Button("Sync") { edit { $0.sync = true } }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 80)
                }.frame(height: BronzePlayerLayout.desktopLook ? max(84, size.height * 0.26) : size.height < 240 ? 44 : 72)
            }
            HStack(spacing: 3) { ForEach(0..<16, id: \.self) { _ in Capsule().fill(Color.purple.opacity(0.3)) } }.frame(height: 3).padding(.vertical, 3)
            GeometryReader { g in
                HStack(spacing: 2) {
                    VStack(spacing: 3) {
                        Text("Oitavas").font(.bronzeUI(BronzePlayerLayout.performanceButtonFontSize(10)))
                        HStack(spacing: 4) {
                            ForEach(1...4, id: \.self) { octave in
                                Button("\(octave)") { edit { $0.octaves = octave } }.buttonStyle(BronzeDeckButtonStyle(palette: arp.octaves == octave ? .green : .dark, selected: arp.octaves == octave, size: BronzePlayerLayout.performanceButtonFontSize(12)))
                            }
                        }
                    }.padding(5).frame(width: g.size.width * 0.30).background(Color(bronzeHex: 0x170f1e)).cornerRadius(4).overlay(RoundedRectangle(cornerRadius: 4).stroke(Color.purple.opacity(0.6)))
                    BronzeParameterCard(title: "Gate", text: String(format: "%.0f%%", arp.gate * 100), value: Binding(get: { (arp.gate - 0.1) / 0.9 }, set: { n in edit { $0.gate = 0.1 + n * 0.9 } }), tint: .green, border: .green, step: 0.01 / 0.9).modifier(BronzeConfigLearn(model: model, target: "arp:\(moduleIndex):gate"))
                    BronzeParameterCard(title: "Swing", text: String(format: "%.0f%%", arp.swing * 100), value: Binding(get: { arp.swing / 0.75 }, set: { n in edit { $0.swing = n * 0.75 } }), tint: .cyan, border: .cyan, step: 0.01 / 0.75).modifier(BronzeConfigLearn(model: model, target: "arp:\(moduleIndex):swing"))
                    HStack(spacing: 6) {
                        VStack(spacing: 4) {
                            Button("Auto Fader") { edit { $0.autoFaderEnabled.toggle() } }.buttonStyle(BronzeDeckButtonStyle(palette: arp.autoFaderEnabled ? .green : .grey, size: BronzePlayerLayout.performanceButtonFontSize(10)))
                            HStack(spacing: 3) {
                                Button("1/1") { edit { $0.autoFaderHalf = false } }.buttonStyle(BronzeDeckButtonStyle(palette: arp.autoFaderHalf ? .blue : .green, size: BronzePlayerLayout.performanceButtonFontSize(10)))
                                Button("1/2") { edit { $0.autoFaderHalf = true } }.buttonStyle(BronzeDeckButtonStyle(palette: arp.autoFaderHalf ? .green : .blue, size: BronzePlayerLayout.performanceButtonFontSize(10)))
                            }
                        }
                        VStack(spacing: 2) {
                            BronzeSkiaControl(kind: .fader, value: Binding(get: { arp.autoFaderDepthDb / 40 },
                                set: { n in edit { $0.autoFaderDepthDb = (n * 80).rounded() / 2 } }),
                                accent: .systemCyan, accessibilityLabel: "Depth do Auto Fader")
                                .frame(width: size.height < 240 ? 28 : 42)
                                .modifier(BronzeConfigLearn(model: model, target: "arp:\(moduleIndex):depth"))
                            Text(String(format: "−%.1f dB", arp.autoFaderDepthDb)).font(.bronzeUI(8)).foregroundStyle(.cyan)
                        }
                    }.padding(5).frame(width: g.size.width * 0.34).background(.black.opacity(0.4)).cornerRadius(4)
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .modifier(BronzeEffectSurface(tint: .pink, fill: 0x38212f))
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
    private func edit(_ change: (inout BronzeArpeggiator) -> Void) { var next = arp; change(&next); model.setArpeggiator(next, moduleIndex: moduleIndex) }
}

struct BronzeNativePulseEditor: View {
    @Environment(\.bronzeContentSize) private var size
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    private var pulse: BronzePulse { model.modulePulses[moduleIndex] }
    var body: some View {
        VStack(spacing: 4) {
            HStack(spacing: 6) {
                VStack(spacing: 3) {
                    ForEach(0..<2, id: \.self) { row in
                        HStack(spacing: 3) {
                            ForEach(0..<4, id: \.self) { column in
                                let division = row * 4 + column
                                Button(BronzePulse.divisions[division]) { edit { $0.division = division; $0.sync = true } }
                                    .buttonStyle(BronzeDeckButtonStyle(palette: pulse.division == division ? .green : .dark, selected: pulse.division == division, size: BronzePlayerLayout.performanceButtonFontSize(9)))
                            }
                        }
                    }
                }.frame(maxWidth: .infinity)
                HStack(spacing: 5) {
                    ForEach([4, 8, 16], id: \.self) { length in
                        Button("\(length)") { edit { $0.length = length } }.buttonStyle(BronzeDeckButtonStyle(palette: pulse.length == length ? .green : .dark, selected: pulse.length == length, size: BronzePlayerLayout.performanceButtonFontSize(12)))
                    }
                    Button("Sync") { edit { $0.sync.toggle() } }.buttonStyle(BronzeDeckButtonStyle(palette: pulse.sync ? .green : .dark, selected: pulse.sync, size: BronzePlayerLayout.performanceButtonFontSize(12)))
                    BronzeParameterCard(title: "Rate", text: pulse.sync ? String(format: "%.0f BPM", model.tempo) : String(format: "%.0f ms", pulse.rateMs), value: Binding(
                        get: { (pulse.rateMs - 20) / 1980 }, set: { n in edit { $0.rateMs = 20 + n * 1980 } }), tint: .green, step: 1.0 / 1980).modifier(BronzeConfigLearn(model: model, target: "pulse:\(moduleIndex):rate")).disabled(pulse.sync)
                }.frame(maxWidth: .infinity)
            }.frame(height: BronzePlayerLayout.desktopLook ? max(86, size.height * 0.26) : size.height < 250 ? 56 : 88)
            VStack(spacing: 3) {
                ForEach(0..<2, id: \.self) { row in
                    HStack(spacing: 3) {
                        ForEach(0..<8, id: \.self) { column in
                            let index = row * 8 + column
                            Button(String(format: "%02d", index + 1)) { edit { $0.steps ^= 1 << index } }
                                .buttonStyle(BronzeDeckButtonStyle(palette: pulse.steps & (1 << index) != 0 ? .green : .dark, selected: pulse.steps & (1 << index) != 0, size: BronzePlayerLayout.performanceButtonFontSize(9)))
                                .disabled(index >= pulse.length).accessibilityLabel("Passo \(index + 1)")
                        }
                    }
                }
            }.frame(height: BronzePlayerLayout.desktopLook ? max(78, size.height * 0.24) : size.height < 250 ? 38 : 62)
            HStack(spacing: 2) {
                ForEach(Array(BronzePulseParameter.allCases.enumerated()), id: \.element.id) { offset, parameter in
                    BronzeParameterCard(title: parameter.definition.name, text: parameter.definition.text(pulse[parameter]), value: Binding(
                        get: { parameter.definition.normalized(pulse[parameter]) }, set: { n in edit { $0[parameter] = parameter.definition.value(n) } }), tint: [.orange, .green, .cyan, .pink, .purple][offset % 5], definition: parameter.definition)
                        .modifier(BronzeConfigLearn(model: model, target: "pulse:\(moduleIndex):\(parameter.rawValue)"))
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .modifier(BronzeEffectSurface(tint: .clear, fill: 0x36261c))
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
    private func edit(_ change: (inout BronzePulse) -> Void) { var next = pulse; change(&next); model.setPulse(next, moduleIndex: moduleIndex) }
}

private struct BronzeSynthPresetTarget: Identifiable { let id: Int }

struct BronzeNativeSynthEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    @State private var selectedOscillator = 0
    @State private var confirmReset = false
    @State private var resetIndex = 0
    @State private var presetToEdit: BronzeSynthPresetTarget?
    private let catalog = BronzeCatSynthCatalog.shared
    private let accent = Color.purple

    var body: some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 400
            let gap: CGFloat = compact ? 4 : 8
            let height: CGFloat = compact ? 32 : 44
            let columns = Array(repeating: GridItem(.flexible(minimum: 0), spacing: 4),
                                count: geometry.size.width < 540 ? 4 : 8)
            VStack(spacing: gap) {
                LazyVGrid(columns: columns, spacing: 4) {
                    ForEach(catalog.presets.indices, id: \.self) { index in
                        let stored = model.workspace.synthPresets[index]
                        let selected = (model.workspace.activeSynthPreset ?? 0) == index
                        Button { model.recallSynthPreset(index) } label: {
                            BronzeSynthPresetFace(name: stored.displayName(at: index), color: stored.color,
                                                  selected: selected, size: compact ? 11 : 14, number: index + 1)
                        }
                            .buttonStyle(.plain)
                            .frame(height: height)
                            .bronzeTapHold(tap: { model.recallSynthPreset(index) }, hold: { presetToEdit = BronzeSynthPresetTarget(id: index) })
                            .accessibilityAction(named: Text("Editar preset")) { presetToEdit = BronzeSynthPresetTarget(id: index) }
                            .accessibilityAddTraits(selected ? .isSelected : [])
                            .accessibilityValue(catalog.presetColor(stored.color).name)
                            .accessibilityIdentifier("bronze.synth.preset.\(index + 1)")
                    }
                }
                if catalog.sections.indices.contains(selectedOscillator) {
                    GeometryReader { board in
                        let columns = board.size.width >= 640 || board.size.width > board.size.height ? 3 : 2
                        let fixed = catalog.sections.indices.dropFirst(3)
                        let rows = (1 + fixed.count + columns - 1) / columns
                        let cardHeight = max(1, (board.size.height - CGFloat(rows - 1) * gap) / CGFloat(rows))
                        LazyVGrid(columns: Array(repeating: GridItem(.flexible(minimum: 0), spacing: gap), count: columns), spacing: gap) {
                            sectionView(catalog.sections[selectedOscillator], oscillator: true)
                                .frame(height: cardHeight)
                            ForEach(fixed, id: \.self) { index in
                                sectionView(catalog.sections[index])
                                    .frame(height: cardHeight)
                            }
                        }
                    }
                } else {
                    Text("Controles indisponíveis").frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                HStack(spacing: gap) {
                    // Liga e desliga o OSC da aba aberta, sem perder o Level dele.
                    if (0..<3).contains(selectedOscillator) {
                        let on = model.synth.oscillatorOn(selectedOscillator)
                        Button(on ? "ON" : "OFF") {
                            var next = model.synth
                            next.setOscillator(selectedOscillator, on: !on)
                            model.setSynth(next)
                        }
                            .buttonStyle(BronzeConfigActionStyle(kind: on ? .on : .off))
                            .frame(width: 135, height: height)
                            .accessibilityLabel("\(catalog.sections[selectedOscillator].name) \(on ? "ligado" : "desligado")")
                            .accessibilityIdentifier("bronze.synth.oscillator.power")
                    }
                    Spacer(minLength: 0)
                    Button("Reset Preset") {
                        resetIndex = model.workspace.activeSynthPreset ?? 0
                        confirmReset = true
                    }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .grey, size: compact ? 12 : 15))
                        .frame(width: 135, height: height)
                }
                // Teclado do Synth: cinco oitavas (C1 a C6), toca só o Synth. Só iPad e Mac: no celular não cabe.
                if BronzePlayerLayout.runsOnIPad || BronzePlayerLayout.desktopLook {
                    BronzePerformanceKeyboard(midiNotes: model.midiKeyboardNotes, range: BronzePerformanceKeyboardView.splitRange) { note, pressed, velocity in
                        model.setModuleScreenNote(.synth, note: note, pressed: pressed, velocity: velocity)
                    }
                    .frame(height: min(130, max(96, geometry.size.height * 0.17)))
                    .overlay(RoundedRectangle(cornerRadius: 6).stroke(Color(bronzeHex: 0xc04dff).opacity(0.45), lineWidth: 1).allowsHitTesting(false))
                    .accessibilityLabel("Teclado do \(BronzeSynth.displayName)")
                }
            }
        }
        .fullScreenCover(item: $presetToEdit) { target in Group { BronzeNativeSynthPresetEditor(model: model, index: target.id) }.bronzePhoneMargins() }
        .alert("Restaurar o preset “\(model.workspace.synthPresets[resetIndex].displayName(at: resetIndex))”?", isPresented: $confirmReset) {
            Button("Cancelar", role: .cancel) {}
            Button("Restaurar", role: .destructive) { model.resetSynthPreset(resetIndex) }
        } message: {
            Text("O som, o nome e a cor deste preset voltarão aos valores de fábrica.")
        }
    }

    private func sectionView(_ section: BronzeCatSynthCatalog.Section, oscillator: Bool = false) -> some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 168
            VStack(alignment: .leading, spacing: compact ? 3 : 6) {
                if oscillator {
                    HStack(spacing: 3) {
                        ForEach(catalog.sections.indices.prefix(3), id: \.self) { index in
                            let group = catalog.sections[index]
                            Button(group.tab ?? group.name) { selectedOscillator = index }
                                .buttonStyle(BronzeDeckButtonStyle(palette: index == selectedOscillator ? .purple : .grey,
                                                                   selected: index == selectedOscillator, size: compact ? 10 : 14))
                                .accessibilityLabel(group.name)
                                .accessibilityAddTraits(index == selectedOscillator ? .isSelected : [])
                                .accessibilityIdentifier("bronze.synth.page.\(index)")
                        }
                    }.frame(height: compact ? 23 : 32)
                } else {
                    Text(section.name).font(.bronzeUI(compact ? 10 : 15))
                        .foregroundStyle(.white).accessibilityAddTraits(.isHeader)
                }
                if section.indices.first == 18 || section.indices.first == 22 {
                    Color.clear.overlay { BronzeLiveContent(source: model.dragTick) { _ in envelopeGraph(section.indices[0]) } }.frame(height: min(84, geometry.size.height * 0.19))
                }
                ForEach(section.indices.filter { catalog.controls[$0].choices != nil }, id: \.self) { i in
                    HStack(spacing: 4) {
                        ForEach(Array((catalog.controls[i].choices ?? []).enumerated()), id: \.offset) { choice, title in
                            Button(title) { set(i, Double(choice)) }
                                .buttonStyle(BronzeDeckButtonStyle(palette: .grey, selected: Int(model.synth.catPatch[i]) == choice, size: compact ? 10 : 14))
                        }
                    }.frame(height: compact ? 22 : 32)
                }
                parameterGrid(section)
            }
            .padding(compact ? 3 : 7)
            .background(BronzeTheme.configurationField, in: RoundedRectangle(cornerRadius: 8))
            .overlay { RoundedRectangle(cornerRadius: 8).strokeBorder(accent.opacity(0.45)).allowsHitTesting(false) }
        }
    }

    private func parameterGrid(_ section: BronzeCatSynthCatalog.Section) -> some View {
        var parameters = section.indices.filter { catalog.controls[$0].choices == nil }
        // Hold is stored separately from the indexed patch, between Attack and Decay.
        if let decay = parameters.firstIndex(of: 19) { parameters.insert(-1, at: decay) }
        return GeometryReader { geometry in
            let columns = max(1, geometry.size.width < 450 && geometry.size.height > geometry.size.width * 0.7
                              ? min(3, parameters.count) : parameters.count)
            let rows = max(1, (parameters.count + columns - 1) / columns)
            let gap: CGFloat = 4
            let height = max(1, (geometry.size.height - CGFloat(rows - 1) * gap) / CGFloat(rows))
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(minimum: 0), spacing: gap), count: columns), spacing: gap) {
                ForEach(parameters, id: \.self) { index in
                    Group {
                        if index == -1 { BronzeEnvelopeControl(model: model, index: 7, parameter: .hold, color: accent, expanded: true) }
                        else { parameter(index) }
                    }.frame(height: height)
                }
            }
        }
    }
    @ViewBuilder private func parameter(_ i: Int) -> some View {
        if (18...21).contains(i) {
            let parameters: [BronzeNativeAppModel.EnvelopeParameter] = [.attack, .decay, .sustain, .release]
            BronzeEnvelopeControl(model: model, index: 7, parameter: parameters[i - 18], color: accent, expanded: true)
        } else {
            let c = catalog.controls[i]
            let d = c.definition(default: BronzeSynth.factoryValues[i])
            // Glide Auto: só desliza quando a nota nova entra em legato.
            let auto = model.synth.glideAuto == true
            BronzeParameterCard(title: c.name, text: d.text(model.synth.catPatch[i] * c.scale), value: Binding(
                get: { d.normalized(model.synth.catPatch[i] * c.scale) },
                set: { set(i, d.value($0) / c.scale) }), tint: accent, border: accent,
                topAction: i == 30 ? "Auto" : nil,
                action: i == 30 ? { var next = model.synth; next.glideAuto = auto ? nil : true; model.setSynth(next) } : nil,
                topSelected: i == 30 ? auto : nil, definition: d, expanded: true)
                .modifier(BronzeConfigLearn(model: model, target: "catsynth:\(i)"))
        }
    }
    private func set(_ i: Int, _ value: Double) {
        var next = model.synth
        next.catPatch[i] = catalog.controls[i].quantize(value)
        model.setSynth(next)
    }
    private func envelopeGraph(_ i: Int) -> some View {
        let v = model.synth.catPatch
        let hold = i == 18 ? model.synth.holdMs / 1000 : 0
        let duration = max(0.001, v[i] + hold + v[i+1] + v[i+3] + 0.3)
        return Canvas { ctx, size in
            let sx = size.width / duration
            let points: [(Double, Double)] = [(0,0),(v[i],1),(v[i]+hold,1),(v[i]+hold+v[i+1],v[i+2]),(duration-v[i+3],v[i+2]),(duration,0)]
            var path = Path()
            for (j, p) in points.enumerated() {
                let pt = CGPoint(x: p.0 * sx, y: (1-p.1) * (size.height-2)+1)
                if j == 0 { path.move(to: pt) } else { path.addLine(to: pt) }
            }
            ctx.stroke(path, with: .color(accent), lineWidth: 2)
        }.accessibilityHidden(true)
    }
}

struct BronzeNativeProcessorEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    let kind: BronzeProcessorKind
    var channel: Binding<BronzeProcessor>? = nil
    /// Canal do Bronze Drummer (0-12, Master 13): o medidor mostra o compressor dele.
    var drummerChannel: Int? = nil
    private var settings: BronzeProcessor { channel?.wrappedValue ?? model.moduleSoundEffects[moduleIndex][kind] }
    var body: some View {
        HStack(spacing: 10) {
            if kind == .compressor {
                compressorMeter("Input", index: 0)
                VStack(spacing: 8) {
                    Text("Ratio").font(.bronzeUI(14))
                    Spacer(minLength: 0)
                    Text("20.0:1").bronzeLiveSlot { BronzeLiveContent(source: model.dragTick) { _ in
                        Text(settings.values.count > 1 ? String(format: "%.1f:1", settings.values[1]) : "4.0:1")
                    } }
                        .font(.bronzeUI(26)).minimumScaleFactor(0.5).lineLimit(1).padding(10)
                        .background(Color(bronzeHex: 0x142431)).cornerRadius(18)
                    Spacer(minLength: 0)
                    Capsule().fill(Color.orange).frame(width: 65, height: 3)
                }.padding(10).frame(maxWidth: 180, maxHeight: .infinity)
                    .background(LinearGradient(colors: [Color(bronzeHex: 0x4a4650), Color(bronzeHex: 0x17151a)], startPoint: .topLeading, endPoint: .bottomTrailing))
                    .cornerRadius(24)
                compressorMeter("Output", index: 1)
            }
            VStack(spacing: 2) {
                HStack(spacing: 2) {
                    ForEach(kind == .compressor ? [0, 1, 4] : Array(kind.parameters.indices), id: \.self) { index in control(index) }
                }
                if kind == .compressor { HStack(spacing: 2) { ForEach([2, 3, 5], id: \.self) { index in control(index) } } }
            }
        }.modifier(BronzeEffectSurface(tint: surfaceTint, fill: surfaceFill))
            .onAppear {
                guard kind == .compressor else { return }
                if let drummerChannel { model.drummerCompressorChannel = drummerChannel } else { model.compressorMeterModule = moduleIndex }
            }
            .onChange(of: drummerChannel) { value in if kind == .compressor, value != nil { model.drummerCompressorChannel = value } }
            .onDisappear {
                guard kind == .compressor else { return }
                if drummerChannel != nil { model.drummerCompressorChannel = nil } else { model.compressorMeterModule = nil }
            }
    }
    private var surfaceTint: Color {
        switch kind { case .chorus: return .purple; case .wah: return .pink; case .phaser: return .blue; case .amp: return .red; default: return .clear }
    }
    private var surfaceFill: UInt32 {
        switch kind { case .chorus: return 0x291d41; case .wah: return 0x3a1a2c; case .phaser: return 0x16233f; case .amp: return 0x3b1a14; default: return 0x403629 }
    }
    private func compressorMeter(_ title: String, index: Int) -> some View {
        BronzeLiveContent(source: model.compressorLevels[index]) { level in
            VStack(spacing: 4) {
                Text(title).font(.bronzeUI(9))
                BronzeMiniMeter(level: level).frame(width: 12)
                Text(level > 0 ? String(format: "%.0f dB", 20 * log10(level)) : "−∞ dB").font(.bronzeUI(8))
            }
        }.frame(width: 42)
    }
    private func control(_ index: Int) -> some View {
        let parameter = kind.parameters[index]
        let color: Color = kind == .compressor ? [.pink, .orange, .cyan, .purple, .green, .yellow][index] : [.pink, .yellow, .purple, .cyan, .green][index % 5]
        return VStack(spacing: 3) {
            BronzeParameterCard(title: kind == .vibes && index == 2 ? "Noise" : parameter.name,
                text: parameter.text(settings.values[index]), value: Binding(get: { parameter.normalized(settings.values[index]) },
                set: { n in edit { $0.values[index] = parameter.value(n) } }), tint: color, definition: parameter)
                .modifier(BronzeConfigLearn(model: model, target: channel != nil ? "" : "fx:\(moduleIndex):\(kind.rawValue):\(index)"))
            if kind == .vibes && index == 2 {
                Button(settings.vinylEnabled ? "ON" : "OFF") { edit { $0.vinylEnabled.toggle() } }
                    .buttonStyle(BronzeDeckButtonStyle(palette: settings.vinylEnabled ? .green : .red)).frame(height: 26)
            }
        }
    }
    private func edit(_ change: (inout BronzeProcessor) -> Void) {
        if let channel { var next = channel.wrappedValue; change(&next); channel.wrappedValue = next; return }
        var effects = model.moduleSoundEffects[moduleIndex]; var processor = effects[kind]
        change(&processor); effects[kind] = processor; model.setSoundEffects(effects, moduleIndex: moduleIndex)
    }
}

struct BronzeNativeEqualizerEditor: View {
    @Environment(\.bronzeContentSize) private var contentSize
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    @State private var selectedBand = 0
    /// Canal do Bronze Drummer: edita este EQ em vez do EQ do módulo.
    var channel: Binding<BronzeEqualizer>? = nil
    /// Índice desse canal no kit (Master = 13): o RTA mostra só ele.
    var drummerChannel: Int? = nil
    private var equalizer: BronzeEqualizer { channel.map { $0.wrappedValue } ?? model.moduleEqualizers[moduleIndex] }
    private func editBand(_ index: Int, _ edit: (inout BronzeEQBand) -> Void) {
        guard let channel else { model.editEQBand(index, moduleIndex: moduleIndex, edit: edit); return }
        var next = channel.wrappedValue; edit(&next.bands[index]); channel.wrappedValue = next
    }
    private let bandColors: [Color] = [.green, .cyan, .pink, .red, .purple]
    var body: some View {
        VStack(spacing: 6) {
            Color.clear.overlay { BronzeLiveContent(source: model.dragTick) { _ in bandPad } }.frame(maxHeight: .infinity)
            HStack(spacing: 2) {
                ForEach(0..<5, id: \.self) { index in readout(index) }
            }.frame(height: contentSize.height < 270 ? 68 : 94)
        }.modifier(BronzeEffectSurface(tint: .cyan, fill: 0x12343d))
    }
    private func readout(_ index: Int) -> some View {
        let band = equalizer.bands[index]
        let small = contentSize.height < 270
        return VStack(spacing: 2) {
            HStack(spacing: 5) {
                Text("\(index + 1)").font(.bronzeUI(small ? 13 : 18)).foregroundStyle(Color.bronzeLight)
                VStack(alignment: .leading, spacing: 1) { Text("0"); Text("0") }.frame(maxWidth: .infinity)
                    .bronzeLiveSlot(alignment: .leading) { BronzeLiveContent(source: model.dragTick) { _ in
                        let band = equalizer.bands[index]
                        VStack(alignment: .leading, spacing: 1) {
                            Text(band.text(.frequency)); Text(band.isCut ? "—" : band.text(.gain))
                        }
                    } }.font(.bronzeUI(small ? 8 : 10)).lineLimit(1).minimumScaleFactor(0.6)
            }
            Spacer(minLength: 0)
            // Low Cut/High Cut: sem fader de Q; a linha fica só para a inclinação (dB/oitava).
            HStack(spacing: 2) {
                if band.isCut {
                    Menu(band.cutStages == 8 ? "Brickwall" : "\(band.cutStages * 12) dB/oct") {
                        ForEach(1...8, id: \.self) { stages in
                            Button(stages == 8 ? "Brickwall" : "\(stages * 12) dB/oct") {
                                editBand(index) { $0.cutStages = stages }
                            }
                        }
                    }.font(.bronzeUI(small ? 9 : 11)).frame(maxWidth: .infinity).accessibilityLabel("Inclinação do corte")
                } else {
                    Text("Q").font(.bronzeUI(8))
                    Color.clear.overlay { BronzeLiveContent(source: model.dragTick) { _ in
                        BronzeEQQualityFader(band: equalizer.bands[index], tint: bandColors[index], label: "Fator Q da banda \(index + 1)") { value in
                            editBand(index) { $0.setNormalized(.quality, value) }
                        }
                    } }
                }
            }.frame(height: small ? 18 : 22)
            if index == 0 || index == 4 {
                HStack(spacing: 2) {
                    ForEach([2, index == 0 ? 0 : 4, index == 0 ? 1 : 3], id: \.self) { type in
                        Button(type == 2 ? "Band" : (type == 0 || type == 4) ? (index == 0 ? "Low Cut" : "High Cut") : "Shelf") {
                            selectedBand = index; editBand(index) { $0.type = type }
                        }.buttonStyle(BronzeDeckButtonStyle(palette: band.type == type ? .green : .grey, selected: band.type == type, size: small ? 7 : 9))
                    }
                }.frame(height: small ? 20 : 26)
            }
        }.padding(5).frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(BronzeTheme.configurationField).cornerRadius(5)
            .overlay(RoundedRectangle(cornerRadius: 5).stroke(selectedBand == index ? Color.white.opacity(0.85) : .clear))
    }

    // Native response graph with directly draggable band handles.
    private var bandPad: some View {
        GeometryReader { geometry in
            let width = max(1, geometry.size.width - 28)
            let height = max(1, geometry.size.height - 28)
            let bands = equalizer.bands
            ZStack(alignment: .topLeading) {
                RoundedRectangle(cornerRadius: 6).fill(Color(bronzeHex: 0x19171d))
                BronzeEQSpectrum(engine: model.engine, moduleIndex: moduleIndex, drummerChannel: drummerChannel)
                    .padding(14).allowsHitTesting(false).accessibilityHidden(true)
                Canvas { context, size in
                    var grid = Path()
                    for frequency in [20.0, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000] {
                        let x = 14 + width * log(frequency / 20) / log(1000)
                        grid.move(to: CGPoint(x: x, y: 14)); grid.addLine(to: CGPoint(x: x, y: height + 14))
                        let label = frequency >= 1000 ? "\(Int(frequency / 1000))k" : "\(Int(frequency))"
                        context.draw(Text(label).font(.system(size: 8)).foregroundColor(.white.opacity(0.65)),
                                     at: CGPoint(x: x, y: size.height - 6))
                    }
                    for db in stride(from: -24.0, through: 24.0, by: 6) {
                        let y = 14 + height * (24 - db) / 48
                        grid.move(to: CGPoint(x: 14, y: y)); grid.addLine(to: CGPoint(x: width + 14, y: y))
                    }
                    context.stroke(grid, with: .color(.white.opacity(0.09)), lineWidth: 1)
                    var individual = Array(repeating: Path(), count: bands.count)
                    var response = Path()
                    let steps = min(350, max(120, Int(width / 2)))
                    for step in 0...steps {
                        let fraction = Double(step) / Double(steps)
                        let frequency = 20 * pow(1000, fraction)
                        let x = 14 + width * fraction
                        var total = 0.0
                        for (index, band) in bands.enumerated() {
                            let gain = band.responseDb(at: frequency)
                            total += gain
                            let point = CGPoint(x: x, y: 14 + height * (24 - min(24, max(-24, gain))) / 48)
                            if step == 0 { individual[index].move(to: point) } else { individual[index].addLine(to: point) }
                        }
                        let point = CGPoint(x: x, y: 14 + height * (24 - min(24, max(-24, total))) / 48)
                        if step == 0 { response.move(to: point) } else { response.addLine(to: point) }
                    }
                    for (index, line) in individual.enumerated() {
                        var fill = line
                        fill.addLine(to: CGPoint(x: 14 + width, y: 14 + height / 2))
                        fill.addLine(to: CGPoint(x: 14, y: 14 + height / 2))
                        fill.closeSubpath()
                        context.fill(fill, with: .color(bandColors[index].opacity(0.11)))
                        context.stroke(line, with: .color(bandColors[index].opacity(0.65)), lineWidth: 1)
                    }
                    context.stroke(response, with: .color(Color(bronzeHex: 0xffc52a)), lineWidth: 2)
                    for db in [-24, -12, 0, 12, 24] {
                        context.draw(Text(db > 0 ? "+\(db)" : "\(db)").font(.system(size: 8)).foregroundColor(.white.opacity(0.7)),
                                     at: CGPoint(x: 3, y: 14 + height * Double(24 - db) / 48), anchor: .leading)
                    }
                }.allowsHitTesting(false)
                let centers = equalizer.bands.map { band in
                    CGPoint(x: 14 + width * band.normalized(.frequency),
                            y: 14 + height * (band.isCut ? 0.5 : 1 - band.normalized(.gain)))
                }
                ForEach(centers.indices, id: \.self) { index in
                    Circle().fill(bandColors[index])
                        .overlay(Circle().stroke(.white.opacity(index == selectedBand ? 1 : 0.65), lineWidth: index == selectedBand ? 2 : 1))
                        .frame(width: 14, height: 14)
                        .position(centers[index])
                        .accessibilityLabel("Banda \(index + 1)")
                        .accessibilityValue("Q \(equalizer.bands[index].text(.quality))")
                        .accessibilityAdjustableAction { direction in
                            editBand(index) { $0.step(.quality, direction: direction == .increment ? 1 : -1) }
                        }
                }
                BronzeEQGraphInput(centers: centers, select: { selectedBand = $0 }, position: { index, location in
                    BronzeInteraction.write { editBand(index) { band in
                        band.setNormalized(.frequency, (location.x - 14) / width)
                        if !band.isCut { band.setNormalized(.gain, 1 - (location.y - 14) / height) }
                    } }
                }, quality: { index, delta in
                    BronzeInteraction.write { editBand(index) { band in
                        band.setNormalized(.quality, band.normalized(.quality) + delta / 240)
                    } }
                }).accessibilityHidden(true)
            }.coordinateSpace(name: "eqBandPad")
        }
        .accessibilityLabel("Posição das bandas: frequência horizontal e ganho vertical")
    }
}

/// Fator Q de uma banda. A posição durante o arraste é dele: o controle do sistema recebia de volta o valor
/// atrasado da tela e ficava indo e voltando embaixo do dedo.
private struct BronzeEQQualityFader: View {
    let band: BronzeEQBand
    let tint: Color
    let label: String
    let change: (Double) -> Void
    @State private var start: Double?
    @State private var live: Double?
    @GestureState private var touching = false
    private func finish() {
        live = nil
        if start != nil { start = nil; BronzeInteraction.end() }
    }
    private var shown: BronzeEQBand {
        guard let live else { return band }
        var next = band
        next.setNormalized(.quality, live)
        return next
    }
    var body: some View {
        let position = min(1, max(0, live ?? band.normalized(.quality)))
        HStack(spacing: 2) {
            GeometryReader { area in
                let thumb = min(20, area.size.height)
                let travel = max(1, area.size.width - thumb)
                ZStack(alignment: .leading) {
                    Capsule().fill(Color.white.opacity(0.16)).frame(height: 4)
                    Capsule().fill(tint).frame(width: thumb / 2 + travel * position, height: 4)
                    Circle().fill(.white).frame(width: thumb, height: thumb).offset(x: travel * position)
                }
                .frame(width: area.size.width, height: area.size.height)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 2).updating($touching) { _, active, _ in active = true }.onChanged { gesture in
                    if start == nil { start = band.normalized(.quality); BronzeInteraction.begin() }
                    let next = min(1, max(0, (start ?? 0) + gesture.translation.width / travel))
                    live = next
                    BronzeInteraction.write { change(next) }
                }.onEnded { _ in finish() })
                .onChange(of: touching) { active in if !active { finish() } }
            }
            Text(shown.text(.quality)).font(.bronzeUI(9)).frame(width: 26)
        }
        .onDisappear { finish() }
        .accessibilityElement(children: .ignore).accessibilityLabel(label).accessibilityValue(shown.text(.quality))
        .accessibilityAdjustableAction { direction in
            change(min(1, max(0, band.normalized(.quality) + (direction == .increment ? 0.02 : -0.02))))
        }
    }
}

/// RTA do gráfico do EQ em camadas próprias. Antes era um Canvas assíncrono e, com os medidores do Bronze
/// Drummer na mesma tela, às vezes ele mostrava por um instante o desenho dos medidores.
private struct BronzeEQSpectrum: UIViewRepresentable {
    let engine: HookKeysNativeEngine
    let moduleIndex: Int
    var drummerChannel: Int? = nil
    func makeUIView(context: Context) -> BronzeEQSpectrumView { BronzeEQSpectrumView(frame: .zero) }
    func updateUIView(_ view: BronzeEQSpectrumView, context: Context) {
        view.follow(engine, moduleIndex: moduleIndex, drummerChannel: drummerChannel ?? -1)
    }
    static func dismantleUIView(_ view: BronzeEQSpectrumView, coordinator: ()) { view.stop() }
}

private final class BronzeEQSpectrumView: UIView {
    private let fill = CAShapeLayer(), output = CAShapeLayer(), input = CAShapeLayer()
    private var levels: [Float] = []
    private var source: (module: Int, channel: Int)?
    private var task: Task<Void, Never>?

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        clipsToBounds = true
        let green = UIColor(red: 0x69 / 255, green: 0xed / 255, blue: 0x91 / 255, alpha: 1)
        fill.fillColor = green.withAlphaComponent(0.12).cgColor
        for (line, color) in [(output, green.withAlphaComponent(0.75)), (input, UIColor(white: 1, alpha: 0.38))] {
            line.fillColor = nil
            line.strokeColor = color.cgColor
            line.lineWidth = 1
            line.lineCap = .round
            line.lineJoin = .round
        }
        for item in [fill, output, input] {
            item.actions = ["path": NSNull(), "position": NSNull(), "bounds": NSNull(), "hidden": NSNull()]
            layer.addSublayer(item)
        }
    }
    required init?(coder: NSCoder) { nil }

    override func layoutSubviews() {
        super.layoutSubviews()
        for item in [fill, output, input] { item.frame = bounds }
        draw()
    }

    func stop() { task?.cancel(); task = nil; source = nil }

    func follow(_ engine: HookKeysNativeEngine, moduleIndex: Int, drummerChannel: Int) {
        if let source, source.module == moduleIndex, source.channel == drummerChannel { return }
        source = (moduleIndex, drummerChannel)
        task?.cancel()
        levels = []
        draw()
        task = Task { @MainActor [weak self] in
            while !Task.isCancelled {
                if BronzeHost.inBackground {
                    do { try await Task.sleep(nanoseconds: 250_000_000) } catch { return }
                    continue
                }
                let start = DispatchTime.now().uptimeNanoseconds
                let next = await Task.detached(priority: .userInitiated) {
                    engine.eqSpectrum(moduleIndex, drummerChannel: drummerChannel)
                        .withUnsafeBytes { Array($0.bindMemory(to: Float.self)) }
                }.value
                guard !Task.isCancelled, let self else { return }
                if !next.isEmpty && next != self.levels { self.levels = next; self.draw() }
                let elapsed = DispatchTime.now().uptimeNanoseconds - start
                if elapsed < 33_333_333 {
                    do { try await Task.sleep(nanoseconds: 33_333_333 - elapsed) } catch { return }
                }
            }
        }
    }

    private func draw() {
        let size = bounds.size, bins = levels.count / 2
        guard bins > 1, size.width > 0, size.height > 0 else {
            for item in [fill, output, input] { item.path = nil }
            return
        }
        for trace in 0...1 {
            let line = curve(offset: trace * bins, bins: bins, size: size)
            if trace == 0 { input.path = line; continue }
            output.path = line
            guard let line, let area = line.mutableCopy() else { fill.path = nil; continue }
            area.addLine(to: CGPoint(x: size.width, y: size.height))
            area.addLine(to: CGPoint(x: 0, y: size.height))
            area.closeSubpath()
            fill.path = area
        }
    }

    private func curve(offset: Int, bins: Int, size: CGSize) -> CGPath? {
        guard levels[offset..<(offset + bins)].contains(where: { $0 > 0.1 / 102 }) else { return nil }
        let step = size.width / CGFloat(bins - 1)
        func y(_ i: Int) -> CGFloat { size.height * (1 - CGFloat(levels[offset + i])) }
        func tangent(_ i: Int) -> CGFloat {
            if i == 0 { return y(1) - y(0) }
            if i == bins - 1 { return y(i) - y(i - 1) }
            let left = y(i) - y(i - 1), right = y(i + 1) - y(i)
            return left * right > 0 ? 2 * left * right / (left + right) : 0
        }
        let line = CGMutablePath()
        var previousY = y(0), previousTangent = tangent(0)
        line.move(to: CGPoint(x: 0, y: previousY))
        for i in 1..<bins {
            let x = CGFloat(i) * step, currentY = y(i), currentTangent = tangent(i)
            line.addCurve(to: CGPoint(x: x, y: currentY),
                          control1: CGPoint(x: x - 2 * step / 3, y: previousY + previousTangent / 3),
                          control2: CGPoint(x: x - step / 3, y: currentY - currentTangent / 3))
            previousY = currentY
            previousTangent = currentTangent
        }
        return line
    }
}

/// Toque dos efeitos direto no UIKit: o som sai no instante em que o dedo encosta, sem esperar a tela
/// decidir se é um toque ou um arraste.
struct BronzeInstantTouch: UIViewRepresentable {
    let press: () -> Void
    let release: () -> Void
    func makeUIView(context: Context) -> TouchView { TouchView() }
    func updateUIView(_ view: TouchView, context: Context) {
        view.press = press
        view.release = release
        view.isUserInteractionEnabled = context.environment.isEnabled
    }
    static func dismantleUIView(_ view: TouchView, coordinator: ()) { view.finish() }

    final class TouchView: UIView {
        var press: () -> Void = {}
        var release: () -> Void = {}
        private var touch: UITouch?
        init() {
            super.init(frame: .zero)
            backgroundColor = .clear
            isAccessibilityElement = false
        }
        required init?(coder: NSCoder) { nil }
        func finish() { if touch != nil { touch = nil; release() } }
        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard touch == nil, let first = touches.first else { return }
            touch = first
            press()
        }
        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { if let touch, touches.contains(touch) { finish() } }
        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { if let touch, touches.contains(touch) { finish() } }
        override func willMove(toWindow window: UIWindow?) {
            super.willMove(toWindow: window)
            if window == nil { finish() }
        }
    }
}

struct BronzeRepeatButton: View {
    @Environment(\.bronzeConfigurationBorders) private var configurationControls
    @Environment(\.bronzeContentSize) private var contentSize
    let label: String
    let accessibilityText: String
    let action: () -> Void
    @GestureState private var pressing = false
    @State private var repetition: Task<Void, Never>?

    var body: some View {
        Text(label).font(.bronzeUI(configurationControls ? 18 : 12))
            .frame(width: configurationControls && contentSize.height > 300 ? 40 : 24, height: configurationControls && contentSize.height > 300 ? 40 : 24)
            .background(Color.bronze.opacity(pressing ? 0.8 : 0.3))
            .clipShape(BronzeTheme.buttonShape)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).updating($pressing) { _, state, _ in state = true })
            .onChange(of: pressing) { down in
                repetition?.cancel()
                if down {
                    action()
                    repetition = Task { @MainActor in
                        do {
                            try await Task.sleep(nanoseconds: 400_000_000)
                            var count = 0
                            while !Task.isCancelled {
                                action()
                                count += 1
                                try await Task.sleep(nanoseconds: count < 12 ? 150_000_000 : 80_000_000)
                            }
                        } catch { /* Finger released, cancelled or view closed. */ }
                    }
                }
            }
            .onDisappear { repetition?.cancel() }
            .accessibilityLabel(accessibilityText)
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { action() }
    }
}

enum BronzePresetPalette {
    static let hex: [UInt32] = [0xff453a, 0xff850a, 0xffd60a, 0xb9ed21,
        0x30e66b, 0x18e0c1, 0x24d4ff, 0x4b8dff, 0x7478ff, 0xa866ff,
        0xd14dff, 0xff45ce, 0xff4f8f, 0xff6347, 0xffb51b, 0x55e268]
    static let colors: [Color] = hex.map(Color.init(bronzeHex:))
    static let order = [2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13]
}

/// Botão de efeito aceso: fica com a própria cor cheia e mais forte (em vez do
/// degradê que apaga) e ganha o contorno animado, enquanto está pressionado e
/// enquanto o som do efeito toca. Fica atrás do nome do efeito.
struct BronzeEffectLight: View {
    @ObservedObject var level: BronzeLiveValue<Double>
    @ObservedObject var pressed: BronzeLiveValue<Bool>
    let color: Color
    var body: some View {
        ZStack {
            if pressed.value || level.value > 0 {
                LinearGradient(colors: [color, color.opacity(0.85)], startPoint: .topLeading, endPoint: .bottomTrailing)
                    .saturation(1.3).brightness(0.06)
                    .shadow(color: color.opacity(0.8), radius: 10)
                BronzePresetHighlight()
            }
        }.allowsHitTesting(false).accessibilityHidden(true)
    }
}

/// Contorno arco-íris do item selecionado. O Core Animation gira o degradê e pulsa o brilho
/// sozinho, fora do app: sem relógio do SwiftUI nem degradê recalculado na CPU a cada quadro
/// (antes isso pesava o tempo todo, inclusive atrás do Settings, no iPad antigo).
/// Com a tela coberta por um modal opaco, o root não redesenha o que está embaixo
/// (o conteúdo também para de observar o model pelo BronzeCoverGate).
struct BronzeCoverFreeze<Content: View>: View, Equatable {
    let covered: Bool
    @ViewBuilder let content: () -> Content
    static func == (lhs: Self, rhs: Self) -> Bool { lhs.covered && rhs.covered }
    var body: some View { content() }
}

struct BronzePresetHighlight: UIViewRepresentable {
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    func makeUIView(context: Context) -> BronzeRainbowBorderView { BronzeRainbowBorderView() }
    func updateUIView(_ view: BronzeRainbowBorderView, context: Context) { view.still = reduceMotion }
}

final class BronzeRainbowBorderView: UIView {
    private static let period: CFTimeInterval = 3
    private let colors = CAGradientLayer()
    private let ring = CAShapeLayer()
    var still = false { didSet { if still != oldValue { restart() } } }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        isAccessibilityElement = false
        backgroundColor = .clear
        colors.type = .conic
        colors.startPoint = CGPoint(x: 0.5, y: 0.5); colors.endPoint = CGPoint(x: 1, y: 0.5)
        ring.fillColor = nil
        ring.strokeColor = UIColor.white.cgColor
        ring.lineWidth = 3
        layer.addSublayer(colors)
        layer.mask = ring
        NotificationCenter.default.addObserver(self, selector: #selector(restart), name: UIApplication.willEnterForegroundNotification, object: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func layoutSubviews() {
        super.layoutSubviews()
        CATransaction.begin(); CATransaction.setDisableActions(true)
        let side = hypot(bounds.width, bounds.height)
        colors.bounds = CGRect(x: 0, y: 0, width: side, height: side)
        colors.position = CGPoint(x: bounds.midX, y: bounds.midY)
        ring.frame = bounds
        ring.path = UIBezierPath(roundedRect: bounds.insetBy(dx: 1.5, dy: 1.5), cornerRadius: max(0, BronzeTheme.buttonCornerRadius - 1.5)).cgPath
        // As mesmas cores do SwiftUI (.red, .yellow…), resolvidas no tema da tela.
        colors.colors = [UIColor.systemRed, .systemYellow, .systemGreen, .systemCyan, .systemBlue, .systemPurple, .systemRed]
            .map { $0.resolvedColor(with: traitCollection).cgColor }
        CATransaction.commit()
        if !still, colors.animation(forKey: "turn") == nil { restart() }
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        if window != nil { restart() }
    }

    @objc private func restart() {
        colors.removeAllAnimations(); layer.removeAllAnimations()
        guard !still, window != nil else { layer.opacity = 1; return }
        // Fase pelo relógio do sistema: todos os contornos acesos giram juntos.
        let now = CACurrentMediaTime()
        let begin = colors.convertTime(now, from: nil) - now.truncatingRemainder(dividingBy: Self.period)
        let turn = CABasicAnimation(keyPath: "transform.rotation.z")
        turn.fromValue = 0; turn.toValue = Double.pi * 2
        turn.duration = Self.period; turn.repeatCount = .infinity; turn.isRemovedOnCompletion = false
        turn.beginTime = begin
        colors.add(turn, forKey: "turn")
        let pulse = CAKeyframeAnimation(keyPath: "opacity")
        pulse.values = (0...24).map { 0.72 + 0.28 * cos(Double($0) / 24 * .pi * 2) }
        pulse.duration = Self.period; pulse.repeatCount = .infinity; pulse.isRemovedOnCompletion = false
        pulse.beginTime = layer.convertTime(now, from: nil) - now.truncatingRemainder(dividingBy: Self.period)
        layer.add(pulse, forKey: "pulse")
    }
}

struct BronzeNativePresetEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    @Environment(\.dismiss) private var dismiss
    @State private var name: String
    @State private var color: Int
    @State private var showLearn = false
    @State private var clearMapping = false

    init(model: BronzeNativeAppModel, index: Int) {
        self.model = model
        self.index = index
        _name = State(initialValue: model.presets[index].name == "Empty" ? "Preset" : model.presets[index].name)
        _color = State(initialValue: model.presets[index].modules == nil && model.presets[index].name == "Empty" ? BronzePresetPalette.order[index % 16] : model.presets[index].color)
    }

    private var target: String { "preset-slot:\(index % 16)" }
    var body: some View {
        BronzeEditDialog(title: "Preset \(index % 16 + 1) · Banco \(["A", "B", "C", "D", "E", "F"][index / 16])", height: 540) {
            VStack(alignment: .leading, spacing: 14) {
                Text("Nome do preset").font(.bronzeUI(13))
                TextField("Nome do preset", text: $name).textFieldStyle(BronzeNativeFieldStyle())
                    .onChange(of: name) { if $0.count > 20 { name = String($0.prefix(20)) } }
                HStack {
                    Text(String(format: "%02d", index % 16 + 1))
                    Text(name).lineLimit(1)
                }.font(.bronzeUI(16)).foregroundStyle(.black).frame(maxWidth: .infinity).frame(height: 48)
                    .background(LinearGradient(colors: [BronzePresetPalette.colors[color], BronzePresetPalette.colors[color].opacity(0.68)], startPoint: .topLeading, endPoint: .bottomTrailing))
                    .clipShape(RoundedRectangle(cornerRadius: 6))
                LazyVGrid(columns: Array(repeating: GridItem(.flexible()), count: 8), spacing: 8) {
                    ForEach(0..<16, id: \.self) { value in
                        Button { color = value } label: {
                            BronzeTheme.buttonShape.fill(BronzePresetPalette.colors[value]).frame(height: 30)
                                .overlay(BronzeTheme.buttonShape.strokeBorder(color == value ? Color.white : .clear, lineWidth: 2))
                        }.buttonStyle(.plain).accessibilityLabel("Cor \(value + 1)")
                    }
                }
                HStack(spacing: 8) {
                    Button { showLearn = true } label: {
                        VStack(spacing: 3) {
                            Text(model.midiSettings.mode == .mx61 ? "Learn PC" : model.midiSettings.mode == .note ? "Learn Note" : "Learn CC")
                            Text(model.controlMapping(target).map { $0.label } ?? "Ainda não mapeado").font(.bronzeUI(10))
                        }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .bronze))
                    Button("Clean") { clearMapping = true }.buttonStyle(BronzeDeckButtonStyle(palette: .red)).frame(width: 90)
                }.frame(height: 48).disabled(model.midiSettings.mode == .cc91)
                if model.midiSettings.mode == .cc91 { Text("Desative o modo compatibilidade para mapear presets.").font(.bronzeUI(11)).foregroundStyle(.orange) }
                BronzePresetTransferControls(model: model, target: .preset(index), height: 44)
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
            Button("OK") {
                if model.presets[index].modules == nil { save() }
                else { model.renamePreset(index, name: name, color: color); dismiss() }
            }.buttonStyle(BronzeDeckButtonStyle(palette: .green))
                .disabled(!model.persistenceAvailable || model.isApplyingSnapshot)
        }
        .fullScreenCover(isPresented: $showLearn) { Group { BronzeMIDILearnDialog(model: model, target: target) }.bronzePhoneMargins() }
        // Import preset: the editor shows the imported name and color, so OK keeps them.
        .onChange(of: model.presets[index].name) { name = $0 == "Empty" ? "Preset" : $0 }
        .onChange(of: model.presets[index].color) { color = $0 }
        .alert("Limpar mapeamento?", isPresented: $clearMapping) {
            Button("Cancelar", role: .cancel) {}
            Button("Limpar", role: .destructive) { model.clearMIDIMapping(target) }
        }
    }

    private func save() {
        model.savePreset(index, name: name, color: color)
        dismiss()
    }
}

struct BronzeButtonStyle: ButtonStyle {
    var active: Bool

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.bronzeUI(12))
            .foregroundStyle(active ? Color.black : Color.white)
            .frame(maxWidth: .infinity, minHeight: 30)
            .padding(.horizontal, 6)
            .background(LinearGradient(colors: (active ? BronzeDeckPalette.green : BronzeDeckPalette.grey).colors.prefix(2).map { $0 }, startPoint: .topLeading, endPoint: .bottomTrailing))
            .overlay(
                BronzeTheme.buttonShape
                    .stroke(active ? Color.white : Color.purple.opacity(0.35), lineWidth: active ? 1.5 : 1)
            )
            .clipShape(BronzeTheme.buttonShape)
            .scaleEffect(configuration.isPressed ? 0.97 : 1)
    }
}

struct BronzeCompactButtonStyle: ButtonStyle {
    @Environment(\.bronzeConfigurationBorders) private var configurationControls
    @Environment(\.bronzeContentSize) private var contentSize
    var active: Bool

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.bronzeUI(configurationControls && contentSize.height > 300 ? 15 : 11))
            .foregroundStyle(active ? Color.black : Color.white)
            .frame(minWidth: configurationControls && contentSize.height > 300 ? 40 : 24, minHeight: configurationControls && contentSize.height > 300 ? 40 : 24)
            .padding(.horizontal, 4)
            .background(LinearGradient(colors: (active ? BronzeDeckPalette.green : BronzeDeckPalette.grey).colors.prefix(2).map { $0 }, startPoint: .topLeading, endPoint: .bottomTrailing))
            .overlay(
                BronzeTheme.buttonShape
                    .stroke(active ? Color.white : Color.purple.opacity(0.35), lineWidth: 1)
            )
            .clipShape(BronzeTheme.buttonShape)
            .scaleEffect(configuration.isPressed ? 0.96 : 1)
    }
}

struct BronzeNativeSoundFontLibrary: View {
    private enum LibraryAlert {
        case download, delete

        var title: String {
            switch self {
            case .download: return "Baixar biblioteca?"
            case .delete: return "Apagar todos os timbres baixados?"
            }
        }
    }

    private static let userColor: UInt32 = 0x7254bb
    // Botões das pastas: Favorites amarelo e User azul (os SF2 do User continuam roxos).
    private static let favoritesColor: UInt32 = 0xf2c230
    private static let userFolderColor: UInt32 = 0x2f7ce6
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let moduleIndex: Int
    @Environment(\.dismiss) private var dismiss
    @State private var showingImporter = false
    @State private var category = "User"
    @State private var selectedSound: BronzeCatalogSound?
    @State private var confirmDownloadAll = false
    @State private var libraryAlert: LibraryAlert?
    @State private var removeUserFont: BronzeNativeAppModel.UserSoundFont?
    @State private var showingDrummerUnlock = false
    @State private var askingDrummerPack = false
    @State private var showingDrummerDownload = false
    @State private var removeFavorite: BronzeModuleFavorite?
    @State private var removePresetFavorite: BronzePresetFavorite?
    /// Categoria escolhida na segunda coluna (dentro da pasta); nil = a primeira.
    @State private var section: String?
    /// Favorites: "Timbres" ou "Presets".
    @State private var favoritesKind = "Timbres"
    /// Botão View: verde = coluna de categorias + 3 por linha; amarelo = o jeito antigo (faixas e 4 por linha).
    @AppStorage(BronzeLibraryLayout.defaultsKey) private var libraryLayout = BronzeLibraryLayout.split
    private var splitLayout: Bool { libraryLayout != BronzeLibraryLayout.bands }
    @State private var selecting = false
    private var folders: [BronzeLibraryFolder] {
        BronzeLibraryFolder.folders(account.categories.filter { $0.visibleModule == nil || $0.visibleModule == moduleIndex + 1 })
    }
    private var userBytes: Double { Double(model.userOnlySoundFontBytes) }
    private var allSounds: [BronzeCatalogSound] { account.availableLibraryDownloads }
    private var allDownloaded: Bool { !allSounds.isEmpty && allSounds.allSatisfy { model.catalogFont($0.id) != nil && !model.catalogNeedsUpdate($0) } }
    private var totalBytes: Double { userBytes + account.availableLibraryDownloadBytes }
    private var downloadAllMessage: String {
        "\(allSounds.count) timbres · Total - \(gigabytes(totalBytes)). Os timbres já instalados serão mantidos."
    }
    private var usesTabletDownloadAlert: Bool {
        #if targetEnvironment(macCatalyst)
        return false
        #else
        return UIDevice.current.userInterfaceIdiom == .pad && !ProcessInfo.processInfo.isiOSAppOnMac
        #endif
    }
    private var busy: Bool { model.loadingSoundFontModule != nil || model.isApplyingSnapshot || model.backupBusy || model.updatingEffects }
    var body: some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 500
            let folders = folders
            let chosenFolder = folders.first { $0.id == category }
            let sections = (chosenFolder?.sections ?? []).compactMap { section -> BronzeLibraryFolder.Section? in
                var section = section
                section.sounds.removeAll { $0.objectKey.isEmpty && model.catalogFont($0.id) == nil }
                return section.sounds.isEmpty ? nil : section
            }
            let soundCount = sections.reduce(0) { $0 + $1.sounds.count }
            let finishedDownloads = allDownloaded
            VStack(spacing: 8) {
                HStack(spacing: 10) {
                    Text("Biblioteca").font(.bronzeUI(compact ? 18 : 24)).foregroundStyle(Color.bronzeLight)
                    Spacer()
                    VStack(spacing: 2) {
                        Text("Total - " + gigabytes(totalBytes)).font(.bronzeUI(compact ? 14 : 19))
                        // Mesmo bloqueada, mostra quantos timbres a biblioteca tem.
                        Text("\(account.libraryTotalSounds) timbres").font(.bronzeUI(compact ? 10 : 13)).foregroundStyle(Color.bronzeLight)
                    }.accessibilityElement(children: .combine).accessibilityIdentifier("bronze.library.total")
                    Spacer()
                    if !account.libraryUnlocked {
                        Button(compact ? "Restaurar" : "Restaurar compras", action: restoreApplePurchase)
                            .buttonStyle(BronzeDeckButtonStyle(palette: .blue))
                            .accessibilityLabel("Restaurar compras da App Store")
                            .disabled(account.storeOperationInProgress)
                    }
                    Button("View") { libraryLayout = splitLayout ? BronzeLibraryLayout.bands : BronzeLibraryLayout.split }
                        .buttonStyle(BronzeDeckButtonStyle(palette: splitLayout ? .green : .yellow)).frame(width: compact ? 60 : 84)
                        .accessibilityLabel(splitLayout ? "View: categorias em coluna" : "View: faixas")
                        .accessibilityIdentifier("bronze.library.view")
                    Button(model.catalogDownloadName != nil ? "Baixado \(model.catalogDownloadCompleted)/\(model.catalogDownloadTotal)" : finishedDownloads ? "Apagar biblioteca" : "Baixar tudo") {
                        if finishedDownloads { libraryAlert = .delete }
                        else if usesTabletDownloadAlert { libraryAlert = .download }
                        else { confirmDownloadAll = true }
                    }
                        .buttonStyle(BronzeDeckButtonStyle(palette: finishedDownloads ? .red : .green)).frame(width: compact ? 105 : 150)
                        .disabled(allSounds.isEmpty || model.backupBusy || model.catalogDownloadName != nil)
                        .accessibilityIdentifier("bronze.library.downloadAll")
                        .alert(libraryAlert?.title ?? "Biblioteca", isPresented: Binding(
                            get: { libraryAlert != nil }, set: { if !$0 { libraryAlert = nil } }
                        ), presenting: libraryAlert) { alert in
                            switch alert {
                            case .download:
                                Button("Baixar tudo") { model.downloadCatalogSounds(allSounds, account: account) }
                            case .delete:
                                Button("Apagar biblioteca", role: .destructive) { model.removeCatalogSounds(allSounds) }
                            }
                            Button("Cancelar", role: .cancel) {}
                        } message: { alert in
                            switch alert {
                            case .download: Text(downloadAllMessage)
                            case .delete: Text("Os timbres oficiais serão apagados deste aparelho. Módulos e presets que os usam ficarão sem esses timbres. Seus SF2 de User serão mantidos.")
                            }
                        }
                }.frame(height: compact ? 38 : 48)
                if model.catalogDownloadName != nil {
                    BronzeCatalogDownloadStatus(model: model).frame(height: compact ? 52 : 62)
                }
                if let error = model.catalogDownloadError {
                    Text(error).font(.bronzeUI(11)).foregroundStyle(.orange).lineLimit(3)
                        .accessibilityIdentifier("bronze.library.downloadError")
                }
                // Sem espaço entre as pastas e a coluna de categorias.
                HStack(alignment: .top, spacing: 5) {
                    VStack(spacing: 5) {
                        ScrollView {
                            VStack(spacing: 5) {
                                categoryButton("User", id: "User", color: Self.userFolderColor, height: compact ? 34 : 42)
                                categoryButton("Favorites", id: "Favorites", color: Self.favoritesColor, height: compact ? 34 : 42)
                                Divider().overlay(Color.gray)
                                ForEach(folders) { value in
                                    categoryButton(value.name, id: value.id, color: value.color, height: compact ? 34 : 42)
                                }
                                if folders.isEmpty {
                                    Text(account.catalogBusy ? "Carregando…" : account.message)
                                        .font(.bronzeUI(10)).foregroundStyle(.secondary)
                                }
                            }
                        }
                        // iPad e Mac: no fim da coluna, embaixo, com espaço depois de Especiales.
                        // Um toque já coloca o Bronze Drummer no módulo.
                        if BronzeNativeAppModel.drummerAvailable && !folders.isEmpty {
                            drummerButton(height: compact ? 34 : 42)
                            // A DAW cuida do áudio do Audio Unit: lá não há entrada de voz.
                            if !BronzeHost.isAudioUnit { vocoderButton(height: compact ? 34 : 42) }
                        }
                    }.frame(width: compact ? 125 : 200)
                    VStack(spacing: 6) {
                        HStack {
                            Text(category == "User" || category == "Favorites" ? category : chosenFolder?.name ?? "Biblioteca").font(.bronzeUI(compact ? 16 : 22))
                            Spacer()
                            Text(category == "User" ? "Total - " + gigabytes(userBytes)
                                 : category == "Favorites" ? (favoritesKind == "Presets" ? "\(model.presetFavorites.count) presets" : "\(model.moduleFavorites.count) timbres")
                                 : "\(soundCount) timbres").font(.bronzeUI(11)).foregroundStyle(.secondary)
                            Button("Clean") { model.clearSoundFont(moduleIndex); dismiss() }.buttonStyle(BronzeDeckButtonStyle(palette: .red)).frame(width: 70, height: 30)
                        }
                        if category != "User", category != "Favorites", let notice = chosenFolder?.notice {
                            Label(notice, systemImage: "exclamationmark.triangle.fill")
                                .font(.bronzeUI(compact ? 11 : 13)).foregroundStyle(Color(red: 1, green: 0.8, blue: 0.3))
                                .frame(maxWidth: .infinity, alignment: .leading)
                                .padding(.horizontal, 10).padding(.vertical, compact ? 5 : 7)
                                .background(RoundedRectangle(cornerRadius: 6).fill(Color(red: 0.32, green: 0.24, blue: 0.05)))
                                .accessibilityIdentifier("bronze.category.notice")
                        }
                        if category == "Favorites" && !splitLayout {
                            bandedFavoritesGrid()
                        } else if category == "Favorites" {
                            // Segunda coluna: Timbres e Presets; a grade fica com 3 por linha.
                            BronzeLibrarySplit(compact: compact) {
                                BronzeLibrarySectionList(items: [("Timbres", "Timbres", Self.favoritesColor), ("Presets", "Presets", Self.favoritesColor)],
                                                         selected: favoritesKind, compact: compact) { favoritesKind = $0 }
                            } content: {
                                favoritesGrid(compact: compact).id(favoritesKind)
                            }
                        } else if category == "User" {
                            GeometryReader { grid in
                                let height: CGFloat = compact ? 40 : 46
                                ScrollView {
                                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4), spacing: 6) {
                                        ForEach(model.userOnlySoundFonts, id: \.id) { entry in
                                            Button { selecting = true; model.selectUserSoundFont(entry, moduleIndex: moduleIndex) } label: {
                                                Text(entry.name).font(.bronzeUI(compact ? 11 : 14)).lineLimit(2).frame(maxWidth: .infinity).frame(height: height)
                                                    .foregroundStyle(.black).modifier(BronzeCatalogSurface(color: Color(bronzeHex: Self.userColor)))
                                                    .overlay { if model.soundFont(forModule: moduleIndex) == entry { BronzePresetHighlight().allowsHitTesting(false) } }
                                            }.buttonStyle(.plain)
                                                .bronzeTapHold(tap: { selecting = true; model.selectUserSoundFont(entry, moduleIndex: moduleIndex) }, hold: { removeUserFont = entry })
                                        }
                                    }
                                    if model.userOnlySoundFonts.isEmpty { Text("Nenhum SF2 adicionado.").foregroundStyle(.secondary).padding(20) }
                                }
                            }
                            Button {
                                if model.userSoundFontLimitReached(libraryUnlocked: account.libraryUnlocked) {
                                    model.controlError = BronzeNativeAppModel.lockedUserSoundFontMessage
                                } else { showingImporter = true }
                            } label: {
                                HStack {
                                    Text("Add SF2"); Spacer()
                                    if !account.libraryUnlocked {
                                        Text("\(model.userOnlySoundFonts.count)/\(BronzeNativeAppModel.lockedUserSoundFontLimit)").font(.bronzeUI(compact ? 11 : 13))
                                    }
                                    Text("+").font(.bronzeUI(24))
                                }
                            }
                                .buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: compact ? 34 : 46)
                        } else if !splitLayout {
                            // Jeito antigo: todas as categorias da pasta em faixas, 4 por linha.
                            BronzeNativeCatalogList(model: model, account: account, moduleIndex: moduleIndex, sections: sections,
                                preview: { selectedSound = $0 }, purchase: buyLibrary, selected: { selecting = true })
                                .id(category)
                        } else {
                            // Segunda coluna com as categorias da pasta; os timbres da escolhida em 3 por linha.
                            let chosen = sections.first { $0.id == section } ?? sections.first
                            BronzeLibrarySplit(compact: compact) {
                                BronzeLibrarySectionList(items: sections.map { ($0.id, $0.name ?? chosenFolder?.name ?? "", $0.color) },
                                                         selected: chosen?.id ?? "", compact: compact) { section = $0 }
                            } content: {
                                BronzeNativeCatalogList(model: model, account: account, moduleIndex: moduleIndex,
                                    sections: chosen.map { [BronzeLibraryFolder.Section(id: $0.id, name: nil, color: $0.color, sounds: $0.sounds)] } ?? [],
                                    columns: 3, preview: { selectedSound = $0 }, purchase: buyLibrary, selected: { selecting = true })
                                    .id(category + "|" + (chosen?.id ?? ""))
                            }
                        }
                    }
                    // Na coluna de categorias, ela encosta nas pastas (sem margem à esquerda).
                    .padding(.vertical, 8).padding(.trailing, 8).padding(.leading, splitLayout && category != "User" ? 0 : 8)
                    .frame(maxWidth: .infinity, maxHeight: .infinity).background(.black.opacity(0.22)).cornerRadius(6)
                }.disabled(busy)
                Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(height: compact ? 36 : 50)
            }.padding(12)
        }.background(BronzeLibraryBackground()).preferredColorScheme(.dark)
        .overlay {
            if let sound = selectedSound {
                ZStack {
                    Color.black.opacity(0.75).ignoresSafeArea()
                    BronzeNativeSoundPreview(model: model, account: account, sound: sound, select: { font in
                        selecting = true
                        model.selectUserSoundFont(font, moduleIndex: moduleIndex, catalogSound: sound)
                    }, close: { selectedSound = nil })
                        .padding(18).frame(maxWidth: 640).background(BronzeTheme.surface).cornerRadius(10).padding(24)
                }.accessibilityIdentifier("bronze.library.preview")
            }
            if model.loadingSoundFontModule == moduleIndex {
                ZStack { Color.black.opacity(0.75).ignoresSafeArea(); ProgressView("Carregando timbre…").padding(30).background(BronzeTheme.surface).cornerRadius(8) }
            }
        }
        .onAppear {
            let folders = folders
            if let sound = model.catalogSound(forModule: moduleIndex) {
                // Abre na pasta que mostra o timbre (o Especiales divide a categoria com o Premium).
                category = folders.first { $0.sections.contains { $0.sounds.contains { $0.id == sound.id } } }?.id
                    ?? folders.first { $0.categoryIDs.contains(sound.categoryID) }?.id ?? sound.categoryID
                section = folders.lazy.flatMap(\.sections).first { $0.sounds.contains { $0.id == sound.id } }?.id
            } else {
                category = model.soundFont(forModule: moduleIndex) == nil ? folders.first?.id ?? "User" : "User"
            }
        }
        .onChange(of: model.loadingSoundFontModule) { loading in
            if selecting && loading == nil { selecting = false; if model.controlError == nil { dismiss() } }
        }
        .confirmationDialog("Apagar favorito?", isPresented: Binding(get: { removeFavorite != nil }, set: { if !$0 { removeFavorite = nil } }), titleVisibility: .visible, presenting: removeFavorite) { favorite in
            Button("Apagar", role: .destructive) { model.removeModuleFavorite(favorite.id); removeFavorite = nil }
            Button("Cancelar", role: .cancel) { removeFavorite = nil }
        } message: { favorite in Text("O favorito \(model.favoriteLabel(favorite)) sai de Favorites. Os presets e o SF2 continuam como estão.") }
        .confirmationDialog("Apagar preset favorito?", isPresented: Binding(get: { removePresetFavorite != nil }, set: { if !$0 { removePresetFavorite = nil } }), titleVisibility: .visible, presenting: removePresetFavorite) { favorite in
            Button("Apagar", role: .destructive) { model.removePresetFavorite(favorite.id); removePresetFavorite = nil }
            Button("Cancelar", role: .cancel) { removePresetFavorite = nil }
        } message: { favorite in Text("O preset \(model.presetFavoriteLabel(favorite)) sai de Favorites. Os presets dos bancos continuam como estão.") }
        .confirmationDialog("Apagar SF2?", isPresented: Binding(get: { removeUserFont != nil }, set: { if !$0 { removeUserFont = nil } }), titleVisibility: .visible, presenting: removeUserFont) { font in
            // O sistema fecha o diálogo (e limpa removeUserFont) antes desta ação:
            // o SF2 vem do próprio diálogo, senão nada era apagado.
            Button("Apagar", role: .destructive) { model.removeUserSoundFont(font); removeUserFont = nil }
            Button("Cancelar", role: .cancel) { removeUserFont = nil }
        } message: { font in Text("O SF2 \(font.name) será apagado deste dispositivo e retirado dos presets que o utilizam.") }
        .confirmationDialog("Baixar biblioteca?", isPresented: $confirmDownloadAll, titleVisibility: .visible) {
            Button("Baixar tudo") { model.downloadCatalogSounds(allSounds, account: account) }
            Button("Cancelar", role: .cancel) {}
        } message: { Text(downloadAllMessage) }
        .fileImporter(isPresented: $showingImporter, allowedContentTypes: [.item], allowsMultipleSelection: false) { result in
            switch result {
            case .success(let urls): if let url = urls.first { selecting = true; model.importSoundFont(url, moduleIndex: moduleIndex, libraryUnlocked: account.libraryUnlocked) }
            case .failure(let error): model.controlError = "Não foi possível abrir o arquivo: \(error.localizedDescription)"
            }
        }
        .alert("Biblioteca SF2", isPresented: Binding(get: { model.controlError != nil }, set: { if !$0 { model.controlError = nil } })) {
            Button("OK") { model.controlError = nil }
        } message: { Text(model.controlError ?? "") }
    }
    private func gigabytes(_ bytes: Double) -> String { String(format: "%.2f GB", bytes / 1_073_741_824) }

    /// Favorites › Timbres (módulos salvos) ou Favorites › Presets (presets inteiros, com o selo Preset).
    private func presetFavoriteTile(_ favorite: BronzePresetFavorite) -> BronzeTile {
        let color = BronzePresetPalette.hex[min(BronzePresetPalette.hex.count - 1, max(0, favorite.preset.color))]
        var tile = BronzeTile(id: favorite.id.uuidString, title: model.presetFavoriteLabel(favorite), color: color)
        tile.identifier = "bronze.presetFavorite.\(tile.title)"
        tile.status = "Preset"
        tile.statusBadge = true
        return tile
    }

    private func moduleFavoriteTile(_ favorite: BronzeModuleFavorite, color: UInt32?) -> BronzeTile {
        var tile = BronzeTile(id: favorite.id.uuidString, title: model.favoriteLabel(favorite), color: color ?? Self.userColor)
        tile.identifier = "bronze.favorite.\(tile.title)"
        tile.status = model.favoriteOrigin(favorite)
        tile.statusBadge = true
        return tile
    }

    /// View amarelo: favoritos em faixas por categoria (como antes) e os presets numa faixa Presets no fim.
    @ViewBuilder private func bandedFavoritesGrid() -> some View {
        if model.moduleFavorites.isEmpty && model.presetFavorites.isEmpty {
            emptyFavorites("Nenhum favorito salvo. Segure o Settings de um módulo (clique direito no Mac) para salvar o timbre com toda a configuração.")
        } else {
            BronzeTileGrid(
                sections: model.favoriteSections.map { section in
                    BronzeTileSection(id: section.id, name: section.name, tiles: section.items.map { moduleFavoriteTile($0, color: section.color) })
                } + (model.presetFavorites.isEmpty ? [] : [BronzeTileSection(id: "presets", name: "Presets", tiles: model.presetFavorites.map(presetFavoriteTile))]),
                tap: { id in
                    if let favorite = model.moduleFavorites.first(where: { $0.id.uuidString == id }) { applyFavorite(favorite) }
                    else if let favorite = model.presetFavorites.first(where: { $0.id.uuidString == id }) { applyPresetFavorite(favorite) }
                },
                hold: { id in
                    if let favorite = model.moduleFavorites.first(where: { $0.id.uuidString == id }) { removeFavorite = favorite }
                    else { removePresetFavorite = model.presetFavorites.first { $0.id.uuidString == id } }
                })
        }
    }

    @ViewBuilder private func favoritesGrid(compact: Bool) -> some View {
        if favoritesKind == "Presets" {
            if model.presetFavorites.isEmpty {
                emptyFavorites("Nenhum preset favorito. Abra o menu de um preset (segure o preset, ou clique direito no Mac) e toque em Salvar nos Favoritos.")
            } else {
                BronzeTileGrid(
                    sections: [BronzeTileSection(id: "presets", name: nil, tiles: model.presetFavorites.map(presetFavoriteTile))],
                    columns: 3,
                    tap: { id in if let favorite = model.presetFavorites.first(where: { $0.id.uuidString == id }) { applyPresetFavorite(favorite) } },
                    hold: { id in removePresetFavorite = model.presetFavorites.first { $0.id.uuidString == id } })
            }
        } else if model.moduleFavorites.isEmpty {
            emptyFavorites("Nenhum favorito salvo. Segure o Settings de um módulo (clique direito no Mac) para salvar o timbre com toda a configuração.")
        } else {
            BronzeTileGrid(
                sections: [BronzeTileSection(id: "timbres", name: nil, tiles: model.favoriteSections.flatMap { section in
                    section.items.map { moduleFavoriteTile($0, color: section.color) }
                })],
                columns: 3,
                tap: { id in if let favorite = model.moduleFavorites.first(where: { $0.id.uuidString == id }) { applyFavorite(favorite) } },
                hold: { id in removeFavorite = model.moduleFavorites.first { $0.id.uuidString == id } })
        }
    }

    private func emptyFavorites(_ text: String) -> some View {
        Text(text).font(.bronzeUI(12)).foregroundStyle(.secondary).multilineTextAlignment(.center).padding(20)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
    }

    private func applyPresetFavorite(_ favorite: BronzePresetFavorite) {
        model.applyPresetFavorite(favorite)
        if model.controlError == nil { dismiss() }
    }

    private func applyFavorite(_ favorite: BronzeModuleFavorite) {
        model.applyModuleFavorite(favorite, moduleIndex: moduleIndex)
        if model.controlError == nil { dismiss() }
    }
    private func buyLibrary(_ sound: BronzeCatalogSound) {
        guard !account.storeOperationInProgress else { return }
        Task {
            do {
                try await account.buyLibraryThroughApple()
                if account.canAccess(sound) { selectedSound = sound }
            } catch {
                model.controlError = error.localizedDescription
            }
        }
    }

    private func restoreApplePurchase() {
        Task {
            do { try await account.restoreApplePurchase() }
            catch { model.controlError = error.localizedDescription }
        }
    }

    // Sempre vermelho, com ou sem o Drummer no módulo. Só com a biblioteca desbloqueada:
    // bloqueada, mostra o cadeado e abre o desbloqueio.
    private func drummerButton(height: CGFloat) -> some View {
        let locked = !account.libraryUnlocked
        return Button {
            if locked { showingDrummerUnlock = true; return }
            // Desbloqueado mas sem o pacote no aparelho: pergunta antes de baixar os SF2 e WAV.
            guard model.drummerPack.installed else { askingDrummerPack = true; return }
            openDrummer()
        } label: {
            Text(locked ? "🔒 \(BronzeNativeAppModel.drummerName)" : BronzeNativeAppModel.drummerName).font(.bronzeUI(12)).lineLimit(2)
                .frame(maxWidth: .infinity).frame(height: height).foregroundStyle(.white)
                .modifier(BronzeCatalogSurface(color: Color(bronzeHex: 0xd62f2f)))
                .contentShape(Rectangle())
        }.buttonStyle(.plain).accessibilityIdentifier("bronze.library.drummer")
            .accessibilityHint(locked ? "Desbloqueie a biblioteca para usar o Bronze Drummer" : "")
            .fullScreenCover(isPresented: $showingDrummerUnlock) { BronzeLibraryUnlockView(account: account) }
            .alert("Pacote adicional", isPresented: $askingDrummerPack) {
                Button("Cancelar", role: .cancel) {}
                Button("Confirmar") {
                    showingDrummerDownload = true
                    model.drummerPack.start {
                        showingDrummerDownload = false
                        // Pacote no aparelho: as peças do kit carregam agora.
                        model.drummerEngine.forgetSources()
                        model.syncDrummerEngine()
                        openDrummer()
                    }
                }
            } message: {
                Text("O Bronze Drummer precisa baixar um pacote adicional com as peças da bateria (\(String(format: "%.0f MB", Double(BronzeDrummerPack.totalBytes) / 1_048_576))). Baixar agora?")
            }
            .background(Color.clear.fullScreenCover(isPresented: $showingDrummerDownload) {
                BronzeDrummerPackDownloadView(pack: model.drummerPack) { showingDrummerDownload = false }.bronzePhoneKeyboard()
            })
    }

    // Vocoder: entra no módulo no lugar do timbre e a tela dele fica no Settings, ao lado do Config.
    private func vocoderButton(height: CGFloat) -> some View {
        Button {
            model.selectVocoder(moduleIndex)
            if model.isVocoder(moduleIndex) { dismiss() }
        } label: {
            Text(BronzeVocoder.displayName).font(.bronzeUI(12)).lineLimit(1)
                .frame(maxWidth: .infinity).frame(height: height).foregroundStyle(.white)
                .modifier(BronzeCatalogSurface(color: Color(bronzeHex: BronzeVocoder.color)))
                .contentShape(Rectangle())
        }.buttonStyle(.plain).disabled(busy).accessibilityIdentifier("bronze.library.vocoder")
    }

    private func openDrummer() {
        model.selectBronzeDrummer(moduleIndex)
        if model.isDrummer(moduleIndex) { dismiss() }
    }

    private func categoryButton(_ title: String, id: String, color: UInt32, height: CGFloat) -> some View {
        // Mesmo estilo da lista de categorias: escura com a faixa da cor, e a escolhida em verde.
        Button { if category != id { section = nil }; category = id } label: {
            BronzeLibraryListRow(name: title, color: color, on: category == id, fontSize: 12, minHeight: height)
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(category == id ? .isSelected : [])
    }
}

/// Biblioteca: a coluna de categorias tem a largura de um timbre (1/4) e a grade fica com os outros 3/4.
/// Fundo da biblioteca: a foto do estúdio cobrindo a tela, presa pelo topo (o letreiro nunca some),
/// com uma camada escura por cima para os timbres continuarem fáceis de ler.
/// No Mac a foto é a 4K (3840) num conjunto só dele: o Mac procura a imagem genérica, não a do iPad.
private struct BronzeLibraryBackground: View {
    #if targetEnvironment(macCatalyst)
    private static let asset = "BronzeLibraryBackgroundMac"
    #else
    private static let asset = "BronzeLibraryBackground"
    #endif
    var body: some View {
        GeometryReader { g in
            Image(Self.asset).resizable().scaledToFill()
                .frame(width: g.size.width, height: g.size.height, alignment: .top).clipped()
                .overlay(Color.black.opacity(0.85))
        }
        .background(BronzeTheme.surface)
        .ignoresSafeArea().allowsHitTesting(false).accessibilityHidden(true)
    }
}

/// Aba Biblioteca do Vocoder: os timbres de Synth, Synth Pad e Lead. O escolhido vira o som do Vocoder.
struct BronzeVocoderLibraryPage: View {
    @Environment(\.bronzeContentSize) private var contentSize
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let moduleIndex: Int
    @State private var section: String?
    @State private var selectedSound: BronzeCatalogSound?
    private var compact: Bool { contentSize.height < 330 }

    var body: some View {
        let sections = BronzeVocoderLibrary.sections(account.categories)
        let current = model.catalogSound(forModule: moduleIndex)
        let chosen = sections.first { $0.id == section } ?? sections.first { $0.sounds.contains { $0.id == current?.id } } ?? sections.first
        BronzeLibrarySplit(compact: compact) {
            BronzeLibrarySectionList(items: sections.map { ($0.id, $0.name ?? "", $0.color) }, selected: chosen?.id ?? "", compact: compact) { section = $0 }
        } content: {
            VStack(spacing: 6) {
                if model.catalogDownloadName != nil { BronzeCatalogDownloadStatus(model: model).frame(height: compact ? 52 : 62) }
                BronzeNativeCatalogList(model: model, account: account, moduleIndex: moduleIndex,
                    sections: chosen.map { [BronzeLibraryFolder.Section(id: $0.id, name: nil, color: $0.color, sounds: $0.sounds)] } ?? [],
                    columns: 3, vocoder: true, preview: { selectedSound = $0 }, purchase: buyLibrary, selected: {})
                    .id(chosen?.id ?? "")
            }
        }
        .padding(compact ? 6 : 10)
        .disabled(model.loadingSoundFontModule != nil || model.isApplyingSnapshot || model.backupBusy || model.updatingEffects)
        .modifier(BronzeEffectSurface(tint: .red, fill: 0x3a1616))
        .overlay {
            if model.loadingSoundFontModule == moduleIndex {
                ProgressView("Carregando timbre…").padding(24).background(BronzeTheme.surface).cornerRadius(8)
            }
        }
        .fullScreenCover(item: $selectedSound) { sound in
            ZStack {
                Color.black.opacity(0.85).ignoresSafeArea()
                BronzeNativeSoundPreview(model: model, account: account, sound: sound, select: { font in
                    model.selectUserSoundFont(font, moduleIndex: moduleIndex, catalogSound: sound, vocoder: true)
                    selectedSound = nil
                }, close: { selectedSound = nil })
                    .padding(18).frame(maxWidth: 640).background(BronzeTheme.surface).cornerRadius(10).padding(24)
            }.preferredColorScheme(.dark).bronzePhoneKeyboard()
        }
    }

    private func buyLibrary(_ sound: BronzeCatalogSound) {
        guard !account.storeOperationInProgress else { return }
        Task {
            do {
                try await account.buyLibraryThroughApple()
                if account.canAccess(sound) { selectedSound = sound }
            } catch { model.controlError = error.localizedDescription }
        }
    }
}

private struct BronzeLibrarySplit<List: View, Content: View>: View {
    let compact: Bool
    @ViewBuilder let list: () -> List
    @ViewBuilder let content: () -> Content
    var body: some View {
        GeometryReader { area in
            let spacing: CGFloat = 6
            HStack(alignment: .top, spacing: spacing) {
                list().frame(width: max(80, (area.size.width - spacing * 3) / 4))
                content().frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
    }
}

/// Jeito de mostrar a biblioteca (botão View), guardado no aparelho e no backup.
enum BronzeLibraryLayout {
    static let defaultsKey = "bronze.libraryLayout"
    static let split = "split"
    static let bands = "bands"
}

/// Linha das colunas da biblioteca (pastas e categorias): escura com a faixa da cor; a escolhida fica verde com borda branca.
private struct BronzeLibraryListRow: View {
    let name: String
    let color: UInt32
    let on: Bool
    let fontSize: CGFloat
    let minHeight: CGFloat
    var body: some View {
        HStack(spacing: 8) {
            RoundedRectangle(cornerRadius: 2).fill(Color(bronzeHex: color)).frame(width: 5)
                .opacity(on ? 0 : 1)
            Text(name).font(.bronzeUI(fontSize)).lineLimit(2).minimumScaleFactor(0.7)
                .multilineTextAlignment(.leading)
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 8).padding(.vertical, 6)
        .frame(maxWidth: .infinity, minHeight: minHeight, alignment: .leading)
        .foregroundStyle(on ? .black : .white)
        .background(on ? AnyView(Color.clear.modifier(BronzeCatalogSurface(color: Color(bronzeHex: 0x2cf604))))
                       : AnyView(RoundedRectangle(cornerRadius: 6).fill(Color.white.opacity(0.06))))
        .overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(on ? Color.white : Color.white.opacity(0.08), lineWidth: on ? 2 : 1))
        .contentShape(Rectangle())
    }
}

/// Lista das categorias da pasta (ou Timbres/Presets em Favorites). A escolhida fica verde.
private struct BronzeLibrarySectionList: View {
    let items: [(id: String, name: String, color: UInt32)]
    let selected: String
    let compact: Bool
    let choose: (String) -> Void
    var body: some View {
        ScrollViewReader { proxy in
            ScrollView {
                VStack(spacing: 4) {
                    ForEach(items, id: \.id) { item in
                        let on = item.id == selected
                        Button { choose(item.id) } label: {
                            BronzeLibraryListRow(name: item.name, color: item.color, on: on,
                                                 fontSize: compact ? 11 : 13, minHeight: compact ? 34 : 40)
                        }
                        .buttonStyle(.plain).id(item.id)
                        .accessibilityAddTraits(on ? .isSelected : [])
                        .accessibilityIdentifier("bronze.library.section.\(item.name)")
                    }
                }
            }
            .onAppear { proxy.scrollTo(selected, anchor: .center) }
        }
    }
}

// Barra de abas que rola de lado, com a barrinha laranja que mostra onde ela está.
private struct BronzeScrollingTabBar<Tabs: View>: View {
    let selectedID: String
    let tabs: Tabs
    @State private var tabsFrame: CGRect = .zero

    init(selectedID: String, @ViewBuilder tabs: () -> Tabs) {
        self.selectedID = selectedID
        self.tabs = tabs()
    }

    var body: some View {
        GeometryReader { bar in
            VStack(spacing: 3) {
                ScrollViewReader { proxy in
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 2) { tabs }
                            .frame(minWidth: bar.size.width, maxHeight: .infinity)
                            .background(GeometryReader { content in
                                let frame = content.frame(in: .named("moduleTabs"))
                                Color.clear
                                    .onAppear { tabsFrame = frame }
                                    .onChange(of: frame) { tabsFrame = $0 }
                            })
                    }
                    .coordinateSpace(name: "moduleTabs")
                    .onAppear { proxy.scrollTo(selectedID, anchor: .center) }
                    .onChange(of: selectedID) { id in
                        withAnimation(.easeOut(duration: 0.2)) { proxy.scrollTo(id, anchor: .center) }
                    }
                }.frame(maxHeight: .infinity)
                moduleTabsIndicator(width: bar.size.width)
            }
        }
    }

    private func moduleTabsIndicator(width: CGFloat) -> some View {
        let content = max(tabsFrame.width, 1)
        let ratio = min(1, width / content)
        let travel = content - width
        let progress = travel > 0 ? min(1, max(0, -tabsFrame.minX / travel)) : 0
        return ZStack(alignment: .leading) {
            Capsule().fill(Color.bronze.opacity(0.18))
            Capsule().fill(Color.bronzeLight)
                .frame(width: width * ratio)
                .offset(x: progress * width * (1 - ratio))
        }
        .frame(width: width, height: 3)
        .opacity(ratio < 0.999 ? 1 : 0)
        .allowsHitTesting(false)
    }
}
