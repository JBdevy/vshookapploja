import SwiftUI
import AVFoundation
import CoreAudioKit

struct BronzeCompatibilityPicker: View {
    @Binding var mode: BronzeCompatibilityMode

    var body: some View {
        BronzeStableMenu(title: mode.title, choices: BronzeCompatibilityMode.allCases.map(\.title), selected: mode.rawValue) {
            if let selected = BronzeCompatibilityMode(rawValue: $0) { mode = selected }
        }.accessibilityLabel("Modo de compatibilidade")
    }
}

private struct BluetoothMIDISetup: UIViewControllerRepresentable {
    func makeUIViewController(context: Context) -> CABTMIDICentralViewController { CABTMIDICentralViewController() }
    func updateUIViewController(_ controller: CABTMIDICentralViewController, context: Context) {}
}

struct BronzeNativeSettingsView: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    @State private var page = 0
    @State private var showingBluetoothMIDI = false
    @State private var showingLibraryUnlock = false
    @Environment(\.dismiss) private var dismiss
    @State private var channels = max(1, AVAudioSession.sharedInstance().outputNumberOfChannels)
    @State private var bufferBusy = false
    @State private var audioError = ""
    @State private var effectiveBufferText = ""
    @State private var deviceSelections: [String] = []
    @State private var audioDevices: [[String: Any]] = []
    @State private var currentAudioDevice = ""
    @State private var currentAudioName = "Saída do sistema"
    @State private var activeOutputName = ""
    @AppStorage("bronze.seamless") private var seamless = false
    @ObservedObject private var appearance = BronzeAppearance.shared
    @State private var showingBackgroundColor = false
    @State private var showingFaderColor = false
    @State private var showingModuleView = false
    @State private var showingModuleColor = false
    @State private var showingRecConfig = false
    @AppStorage("bronze.audioBuffer") private var buffer = 256
    @AppStorage("bronze.sampleRate") private var sampleRate = 48000
    @AppStorage(BronzeVoiceInput.deviceKey) private var inputDevice = ""
    @AppStorage(BronzeVoiceInput.channelKey) private var inputChannel = -1
    @State private var inputDevices: [[String: Any]] = []
    private var chosenInput: [String: Any]? { inputDevices.first { ($0["id"] as? String) == inputDevice } }
    private var inputName: String { chosenInput?["name"] as? String ?? (inputDevice.isEmpty ? "Padrão do sistema" : "Dispositivo indisponível") }
    private var inputChannels: Int { min(64, max(1, (chosenInput?["channels"] as? NSNumber)?.intValue ?? 1)) }
    private var session: AVAudioSession { .sharedInstance() }
    private let busNames = ["Playlist", "Pads", "Effects", "Metrônomo", "Módulos"]

    var body: some View {
        GeometryReader { g in
            let compact = g.size.height < 500
            let controlHeight: CGFloat = compact ? 30 : 48
            let cardHeight: CGFloat = compact ? 56 : 76
            VStack(spacing: compact ? 8 : BronzePlayerLayout.scaledDesktop ? 6 : 18) {
                Text(page == 0 ? "Settings" : page == 1 ? "Dispositivos MIDI" : "Dispositivo de áudio")
                    .font(.bronzeUI(compact ? 20 : 30)).foregroundStyle(Color.bronzeLight)
                Spacer(minLength: 0)
                if page == 0 {
                    VStack(spacing: 8) {
                        // No Audio Unit a DAW cuida do áudio e do MIDI.
                        if !BronzeHost.isAudioUnit {
                            HStack(spacing: 8) {
                                navigationCard("Dispositivos MIDI", detail: "Teclados e controladores MIDI conectados", height: cardHeight) { page = 1 }
                                navigationCard("Dispositivo de áudio", detail: "Entrada, saída, buffer e canais", height: cardHeight) { page = 2 }
                                if BronzeRecordingSupport.available && account.libraryUnlocked {
                                    navigationCard("Config Rec", detail: "O que entra na gravação do botão REC", height: cardHeight) { showingRecConfig = true }
                                        .accessibilityIdentifier("bronze.settings.rec")
                                        .fullScreenCover(isPresented: $showingRecConfig) { recConfig.bronzePhoneZoom(1.36, needed: 550).bronzePhoneKeyboard() }
                                }
                            }
                        }
                        HStack(spacing: 8) {
                            settingsCard(height: cardHeight) {
                                VStack(alignment: .leading, spacing: 4) {
                                    Text("Modo de compatibilidade").font(.bronzeUI(compact ? 12 : 15))
                                    BronzeCompatibilityPicker(mode: Binding(get: { model.midiSettings.mode }, set: model.setCompatibility))
                                        .frame(height: compact ? 28 : 36)
                                }
                            }.accessibilityElement(children: .contain)
                                .accessibilityIdentifier("bronze.settings.compatibilityCard")
                            settingToggle("Troca de preset sem corte", detail: "Maior consumo de RAM.", value: $seamless, height: cardHeight)
                        }
                        HStack(spacing: 8) {
                            settingToggle("Modo Lite", detail: "Desativa o Organ e libera a memória das amostras.",
                                          value: Binding(get: { model.liteMode }, set: model.setLiteMode), height: cardHeight)
                                .accessibilityIdentifier("bronze.settings.lite")
                            navigationCard(account.libraryUnlocked ? "Biblioteca desbloqueada" : "Desbloquear biblioteca",
                                           detail: "Acesse uma compra existente com e-mail e CPF.", height: cardHeight) {
                                showingLibraryUnlock = true
                            }
                            .disabled(account.libraryUnlocked)
                            .accessibilityIdentifier("bronze.settings.libraryUnlock")
                            .fullScreenCover(isPresented: $showingLibraryUnlock) { BronzeLibraryUnlockView(account: account) }
                        }
                        HStack(spacing: 8) {
                            navigationCard("Background", detail: "Cor do fundo da interface", height: cardHeight) { showingBackgroundColor = true }
                                .accessibilityIdentifier("bronze.settings.background")
                                .fullScreenCover(isPresented: $showingBackgroundColor) {
                                    Group { BronzeColorChoiceDialog(title: "Background", detail: "Cor do fundo da interface, atrás dos módulos.",
                                        choices: BronzeAppearance.backgroundChoices, defaultHex: BronzeAppearance.defaultBackground,
                                        hex: $appearance.background) }.bronzePhoneZoom(1.36, needed: 550).bronzePhoneMargins()
                                }
                            navigationCard("Background Módulos", detail: "Cor do fundo dos módulos", height: cardHeight) { showingModuleColor = true }
                                .accessibilityIdentifier("bronze.settings.modules")
                                .fullScreenCover(isPresented: $showingModuleColor) {
                                    Group { BronzeColorChoiceDialog(title: "Background Módulos", detail: "Cor do fundo dos cartões dos módulos.",
                                        choices: BronzeAppearance.moduleChoices, defaultHex: BronzeAppearance.defaultModules,
                                        hex: $appearance.modules) }.bronzePhoneZoom(1.36, needed: 550).bronzePhoneMargins()
                                }
                            navigationCard("Fader", detail: "Cor da alça dos faders de volume", height: cardHeight) { showingFaderColor = true }
                                .accessibilityIdentifier("bronze.settings.fader")
                                .fullScreenCover(isPresented: $showingFaderColor) {
                                    Group { BronzeColorChoiceDialog(title: "Fader", detail: "Cor da alça dos faders de volume dos módulos.",
                                        choices: BronzeAppearance.faderChoices, defaultHex: BronzeAppearance.defaultFader,
                                        hex: $appearance.fader) }.bronzePhoneZoom(1.36, needed: 550).bronzePhoneMargins()
                                }
                            navigationCard("View", detail: "Botões que aparecem nos módulos", height: cardHeight) { showingModuleView = true }
                                .accessibilityIdentifier("bronze.settings.view")
                                .fullScreenCover(isPresented: $showingModuleView) { BronzeModuleViewDialog().bronzePhoneZoom(1.36, needed: 550).bronzePhoneMargins() }
                        }
                        BronzeBackupControls(model: model, account: account, height: controlHeight)
                    }.frame(maxWidth: 1000)
                } else if page == 1 {
                    LazyVGrid(columns: [GridItem(.flexible(), spacing: 12), GridItem(.flexible(), spacing: 12)], spacing: compact ? 12 : 24) {
                        ForEach(0..<3, id: \.self) { index in
                            audioField("Dispositivo MIDI \(index + 1)", compact: compact) {
                                let devices = model.midiDevices
                                BronzeStableMenu(title: deviceName(index), choices: ["Nenhum"] + devices.map(\.name),
                                    selected: devices.firstIndex(where: { deviceSelections.indices.contains(index) && $0.id == deviceSelections[index] }).map { $0 + 1 } ?? 0) { selected in
                                        selectDevice(index, id: selected == 0 ? "" : devices[selected - 1].id)
                                    }.frame(height: controlHeight)
                            }
                        }
                        Button("Buscar MIDI Bluetooth") { showingBluetoothMIDI = true }
                            .buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: controlHeight)
                    }.frame(maxWidth: 760)
                } else {
                    BronzeCompactScroll(enabled: compact || BronzePlayerLayout.scaledDesktop) {
                    LazyVGrid(columns: [GridItem(.flexible(), spacing: 12), GridItem(.flexible(), spacing: 12)], spacing: compact ? 6 : 16) {
                        audioField("Dispositivo de entrada", compact: compact) {
                            BronzeStableMenu(title: inputName, choices: inputDevices.compactMap { $0["name"] as? String },
                                selected: inputDevices.firstIndex { ($0["id"] as? String) == inputDevice } ?? -1) { index in
                                    guard inputDevices.indices.contains(index), let id = inputDevices[index]["id"] as? String else { return }
                                    if id != inputDevice { inputDevice = id; inputChannel = -1; model.voiceInputChanged() }
                                }.frame(height: controlHeight).accessibilityIdentifier("bronze.audio.input")
                            Text("Voz do Vocoder").font(.bronzeUI(compact ? 8 : 10)).foregroundStyle(.secondary)
                        }
                        audioField("Dispositivo de saída", compact: compact) {
                            BronzeStableMenu(title: currentAudioName,
                                choices: audioDevices.compactMap { $0["name"] as? String },
                                selected: audioDevices.firstIndex { ($0["id"] as? String) == currentAudioDevice } ?? -1) { index in
                                    guard audioDevices.indices.contains(index), let id = audioDevices[index]["id"] as? String else { return }
                                    selectAudioDevice(id)
                                }.frame(height: controlHeight).accessibilityIdentifier("bronze.audio.output")
                            #if targetEnvironment(macCatalyst)
                            Text("Altera a saída de áudio do macOS.").font(.bronzeUI(compact ? 8 : 10)).foregroundStyle(.secondary)
                            #else
                            if !activeOutputName.isEmpty {
                                Text("Em uso: \(activeOutputName)").font(.bronzeUI(compact ? 8 : 10)).foregroundStyle(.secondary)
                                    .lineLimit(1).truncationMode(.middle)
                            }
                            #endif
                        }
                        audioField("Canal de entrada", compact: compact) {
                            BronzeStableMenu(title: inputChannel < 0 ? "Todos" : "Entrada \(inputChannel + 1)",
                                choices: ["Todos"] + (0..<inputChannels).map { "Entrada \($0 + 1)" }, selected: inputChannel + 1) { index in
                                    inputChannel = index - 1; model.voiceInputChanged()
                                }.frame(height: controlHeight).accessibilityIdentifier("bronze.audio.inputChannel")
                        }
                        audioField("Buffer Size", compact: compact) {
                            BronzeStableMenu(title: "\(buffer)", choices: ["64", "128", "256", "512"], selected: [64, 128, 256, 512].firstIndex(of: buffer) ?? -1) {
                                changeAudio(frames: [64, 128, 256, 512][$0], rate: sampleRate)
                            }.frame(height: controlHeight)
                            Text(effectiveBufferText).font(.bronzeUI(compact ? 8 : 10)).foregroundStyle(.secondary)
                                .lineLimit(1).minimumScaleFactor(0.7).accessibilityIdentifier("bronze.audio.effectiveBuffer")
                        }
                        ForEach([4, 0, 1, 2, 3], id: \.self) { bus in
                            audioField("Saídas - \(busNames[bus])", compact: compact) {
                                let routes = BronzeAudioRouteOption.available(channels: channels)
                                let selected = routes.firstIndex { $0.start == model.mixer.channelStart(bus) && $0.count == model.mixer.channelCount(bus) }
                                BronzeStableMenu(title: selected.map { routes[$0].title } ?? "Indisponível",
                                    choices: routes.map(\.title), selected: selected ?? -1) { index in
                                        model.setMixerRoute(bus, start: routes[index].start, count: routes[index].count)
                                    }.frame(height: controlHeight)
                            }
                        }
                        audioField("Sample Rate", compact: compact) {
                            BronzeStableMenu(title: sampleRate == 44100 ? "44.100 Hz" : "48.000 Hz", choices: ["44.100 Hz", "48.000 Hz"], selected: sampleRate == 44100 ? 0 : 1) {
                                changeAudio(frames: buffer, rate: $0 == 0 ? 44100 : 48000)
                            }.frame(height: controlHeight)
                        }
                    }.frame(maxWidth: 760).disabled(bufferBusy)
                    }
                    if bufferBusy { ProgressView("Ajustando áudio…") }
                    if !audioError.isEmpty { Text(audioError).foregroundStyle(.orange).font(.bronzeUI(11)) }
                }
                Spacer(minLength: 0)
                if BronzePlayerLayout.mobile && page == 0 {
                    HStack(spacing: 12) {
                        if let url = URL(string: "https://www.privacidade.vshook.app/hook-keys/") {
                            Link("Privacidade", destination: url)
                                .accessibilityLabel("Política de privacidade")
                        }
                    }.font(.bronzeUI(compact ? 12 : 14))
                }
                Button("Voltar") { if page == 0 { dismiss() } else { page = 0 } }
                    .accessibilityIdentifier("bronze.settings.back").buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(height: compact ? 36 : 50)
            }.padding(12).frame(width: g.size.width, height: g.size.height)
        }.bronzePhoneZoom(1.36, needed: 550).background(BronzeScreenBackground()).preferredColorScheme(.dark).environment(\.bronzeConfigurationBorders, true)
        .sheet(isPresented: $showingBluetoothMIDI, onDismiss: { model.refreshMidiDevices() }) {
            NavigationView {
                BluetoothMIDISetup().navigationTitle("MIDI Bluetooth").navigationBarTitleDisplayMode(.inline)
                    .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Concluir") { showingBluetoothMIDI = false } } }
            }.navigationViewStyle(.stack).bronzePhoneKeyboard()
        }
        .onReceive(NotificationCenter.default.publisher(for: AVAudioSession.routeChangeNotification).receive(on: RunLoop.main)) { _ in
            refreshAudioStatus()
            #if targetEnvironment(macCatalyst)
            if !bufferBusy { resumeAudioRoute() }
            #endif
        }
        .onReceive(Timer.publish(every: 1, on: .main, in: .common).autoconnect()) { _ in
            if page == 2 && !bufferBusy { refreshAudioStatus() }
        }
        // O iOS só lista as entradas com a sessão de entrada ligada: fica ligada só com esta página aberta.
        .onChange(of: page) { page in browseInputs(page == 2) }
        .onDisappear { browseInputs(false) }
        .onAppear { guard !BronzeHost.isAudioUnit else { return }; refreshAudioStatus(); model.refreshMidiDevices(); deviceSelections = UserDefaults.standard.stringArray(forKey: "bronze.midiDevices") ?? Array(model.midiDevices.prefix(3).map(\.id)) }
        .onChange(of: seamless) { enabled in
            model.engine.setSeamlessPresetSwitching(enabled)
            model.preparePresetSounds()
        }
    }
    private static let recDetails = [
        1: "Música tocando na playlist", 2: "Pads de ambiente", 4: "Pads de efeito (FX)",
        8: "Metrônomo", 16: "Teclados: módulos, Organ e Synth",
    ]
    private var recConfig: some View {
        BronzeEditDialog(title: "Config Rec", height: 520) {
            VStack(spacing: 6) {
                ForEach(BronzeRecordingSupport.sources, id: \.bit) { source in
                    settingToggle(source.name, detail: Self.recDetails[source.bit] ?? "",
                        value: Binding(get: { model.recordSources & source.bit != 0 },
                                       set: { model.setRecordSource(source.bit, enabled: $0) }), height: 56)
                        .accessibilityIdentifier("bronze.settings.rec.\(source.bit)")
                }
                Text(model.recording ? "Pare a gravação para mudar." : "Gera um WAV estéreo (L/R) na playlist My Record. Deixe pelo menos uma fonte ligada.")
                    .font(.bronzeUI(11)).foregroundStyle(.secondary).padding(.top, 4)
            }.disabled(model.recording)
        } actions: {
            Button("Fechar") { showingRecConfig = false }.buttonStyle(BronzeDeckButtonStyle(palette: .grey))
        }
    }
    private func audioField<Content: View>(_ title: String, compact: Bool, @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.bronzeUI(compact ? 10 : 15)).foregroundStyle(Color.bronzeLight)
            content()
        }.padding(.horizontal, 6).padding(.vertical, compact ? 2 : 4)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
    }

    private func settingsCard<Content: View>(height: CGFloat, @ViewBuilder content: () -> Content) -> some View {
        content().padding(.horizontal, 10)
            .frame(maxWidth: .infinity, minHeight: height, maxHeight: height, alignment: .leading)
            .background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
            .contentShape(Rectangle())
    }

    private func settingToggle(_ name: String, detail: String, value: Binding<Bool>, height: CGFloat) -> some View {
        Button { value.wrappedValue.toggle() } label: {
            settingsCard(height: height) {
                HStack(spacing: 12) {
                    VStack(alignment: .leading, spacing: 5) {
                        Text(name).font(.bronzeUI(14))
                        Text(detail).font(.bronzeUI(10)).foregroundStyle(Color(white: 0.88)).lineLimit(2)
                    }.frame(maxWidth: .infinity, alignment: .leading)
                    Capsule().fill(value.wrappedValue ? Color.bronze : Color.gray.opacity(0.4))
                        .frame(width: 46, height: 28)
                        .overlay(Circle().fill(.white).frame(width: 22, height: 22)
                            .offset(x: value.wrappedValue ? 9 : -9))
                        .allowsHitTesting(false)
                }
            }
        }.buttonStyle(.plain)
            .accessibilityLabel(name).accessibilityValue(value.wrappedValue ? "Ativado" : "Desativado")
    }

    private func navigationCard(_ title: String, detail: String, height: CGFloat, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            settingsCard(height: height) {
                VStack(alignment: .leading, spacing: 5) {
                    Text(title).font(.bronzeUI(16))
                    Text(detail).font(.bronzeUI(10)).foregroundStyle(Color(white: 0.88)).lineLimit(2)
                }
            }
        }.buttonStyle(.plain)
    }
    private func infoCard(_ title: String, value: String) -> some View {
        VStack(spacing: 12) { Text(title).font(.bronzeUI(13)).foregroundStyle(Color.bronzeLight); Text(value).font(.bronzeUI(14)).lineLimit(2) }
            .frame(maxWidth: .infinity, minHeight: 70).padding(6).background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
    }
    private func deviceName(_ index: Int) -> String {
        guard deviceSelections.indices.contains(index), !deviceSelections[index].isEmpty else { return "Nenhum" }
        return model.midiDevices.first { $0.id == deviceSelections[index] }?.name ?? "Dispositivo indisponível"
    }
    private func selectDevice(_ index: Int, id: String) {
        while deviceSelections.count < 3 { deviceSelections.append("") }
        deviceSelections[index] = id
        UserDefaults.standard.set(deviceSelections, forKey: "bronze.midiDevices")
        model.refreshMidiDevices()
    }
    private func changeAudio(frames: Int, rate: Int) {
        guard !bufferBusy else { return }
        bufferBusy = true; audioError = ""
        let engine = model.engine
        let channels = channels
        DispatchQueue.global(qos: .userInitiated).async {
            let success = engine.setAudioOutputDeviceId("", channels: channels, bufferFrames: frames, sampleRate: Double(rate), preserveEngine: true)
            DispatchQueue.main.async {
                bufferBusy = false
                if success { buffer = frames; sampleRate = rate } else { audioError = engine.lastAudioErrorMessage }
                refreshAudioStatus()
            }
        }
    }
    private func selectAudioDevice(_ id: String) {
        guard !bufferBusy else { return }
        guard model.engine.selectSystemAudioOutputDeviceId(id) else {
            audioError = model.engine.lastAudioErrorMessage
            refreshAudioStatus()
            return
        }
        // Alto-falante e interfaces trocam a categoria/rota da sessão: o motor reabre o stream.
        resumeAudioRoute()
    }
    private func browseInputs(_ enabled: Bool) {
        let engine = model.engine
        DispatchQueue.global(qos: .userInitiated).async {
            engine.setInputBrowsing(enabled)
            DispatchQueue.main.async { if enabled { refreshAudioStatus() } }
        }
    }
    private func resumeAudioRoute() {
        guard !bufferBusy else { return }
        bufferBusy = true; audioError = ""
        let engine = model.engine
        let frames = buffer, rate = sampleRate
        DispatchQueue.global(qos: .userInitiated).asyncAfter(deadline: .now() + 0.35) {
            let success = engine.refreshAudioRoute(withBufferFrames: frames, sampleRate: Double(rate))
            DispatchQueue.main.async {
                bufferBusy = false
                if !success { audioError = engine.lastAudioErrorMessage }
                refreshAudioStatus()
            }
        }
    }
    private func refreshAudioStatus() {
        audioDevices = model.engine.listAudioOutputDevices()
        inputDevices = model.engine.listAudioInputDevices()
        currentAudioDevice = model.engine.selectedAudioOutputDeviceId()
        let selected = audioDevices.first { ($0["id"] as? String) == currentAudioDevice }
        activeOutputName = session.currentRoute.outputs.map(\.portName).joined(separator: " · ")
        currentAudioName = selected?["name"] as? String ?? activeOutputName
        channels = max(1, (selected?["channels"] as? NSNumber)?.intValue ?? session.outputNumberOfChannels)
        let frames = model.engine.effectiveBufferFrames
        let rate = model.engine.effectiveSampleRate
        let duration = rate > 0 ? Double(frames) / rate : 0
        effectiveBufferText = frames > 0
            ? String(format: "Em uso: %d amostras · %.2f ms", frames, duration * 1000)
            : "Buffer efetivo indisponível"
    }
}

/// Celular: a lista rola quando não cabe na altura; nas telas grandes fica fixa.
private struct BronzeCompactScroll<Content: View>: View {
    let enabled: Bool
    @ViewBuilder let content: () -> Content
    var body: some View {
        if enabled {
            ScrollView(showsIndicators: false) { content().frame(maxWidth: .infinity) }.layoutPriority(1)
        } else { content() }
    }
}
