import SwiftUI

extension Color {
    init(bronzeHex value: UInt32) {
        self.init(red: Double((value >> 16) & 255) / 255,
                  green: Double((value >> 8) & 255) / 255, blue: Double(value & 255) / 255)
    }
}

extension Font {
    static func bronzeUI(_ size: CGFloat) -> Font {
        // A fonte de antes vale também no visual novo (pedido do usuário).
        .custom("JetBrainsMono-ExtraBold", fixedSize: size)
    }
}

extension BronzePlayerLayout {
    static let runsOnMac = ProcessInfo.processInfo.isMacCatalystApp || ProcessInfo.processInfo.isiOSAppOnMac
    @MainActor static var runsOnIPad: Bool { !runsOnMac && UIDevice.current.userInterfaceIdiom == .pad }
    /// Celular (iPhone) com a tela baixa: os espaços entre os controles diminuem.
    @MainActor static func compactPhone(_ compact: Bool) -> Bool { compact && !runsOnMac && !runsOnIPad }

    static func performanceButtonFontSize(_ size: CGFloat) -> CGFloat {
        runsOnMac ? size + 6 : size
    }
}

enum BronzeDeckPalette {
    case bronze, blue, green, red, music, yellow, purple, cyan, pink, grey, presetGrey, dark
    /// Mesmo laranja da roda Mod quando ela sobe (Settings, Pads, BPM, Config).
    case modOrange
    var colors: [Color] {
        if BronzeTheme.modern, let modern = modernHex { return modern.map(Color.init(bronzeHex:)) }
        return classicColors
    }
    /// Cores do visual clássico (Settings e o botão da biblioteca continuam assim).
    var classicColors: [Color] {
        let hex: [UInt32]
        switch self {
        case .bronze: hex = [0xe8ad70, 0x6f3518, 0xc8874a]
        case .modOrange: hex = [0xffad45, 0xe95b08, 0xffc477]
        case .blue: hex = [0x174f8e, 0x061b38, 0x347bc0]
        case .music: return Array(repeating: BronzeTheme.musicBackground, count: 3)
        case .green: hex = [0x18874e, 0x064526, 0x459a6b]
        case .red: hex = [0xf05a4f, 0x851916, 0xff887d]
        case .yellow: hex = [0xffe15a, 0xc97908, 0xfff19a]
        case .purple: hex = [0xbd63ff, 0x6922a6, 0xdda5ff]
        case .cyan: hex = [0x19c9d8, 0x075660, 0x8bf0ff]
        case .pink: hex = [0xff5f9e, 0x8d1450, 0xffa8cb]
        case .grey: hex = [0x343e50, 0x151c29, 0x68768e]
        case .presetGrey: hex = [0x616161, 0x424242, 0x494949]
        case .dark: hex = [0x2c2334, 0x110b17, 0x514558]
        }
        return hex.map(Color.init(bronzeHex:))
    }
    /// Visual novo: topo, base e contorno de cada cor.
    private var modernHex: [UInt32]? {
        switch self {
        case .bronze: return [0xf6b467, 0xb8642a, 0xffd29a]
        case .modOrange: return nil
        case .blue: return [0x3b6fe0, 0x1a3478, 0x7fa4ff]
        case .music: return nil
        case .green: return [0x23b26d, 0x0d6b3f, 0x6fe0a6]
        case .red: return [0xf0544c, 0x9a1e1a, 0xff9a92]
        case .yellow: return [0xffd84d, 0xd08a0c, 0xfff0a0]
        case .purple: return [0x9b6cff, 0x4b2aa8, 0xc7b0ff]
        case .cyan: return [0x22c7d6, 0x0a6470, 0x9cf2fb]
        case .pink: return [0xff6aa6, 0x9a1d5a, 0xffb3d1]
        case .grey: return [0x2b3346, 0x181d29, 0x4a5570]
        case .presetGrey: return [0x3a4052, 0x262b38, 0x4d5468]
        case .dark: return [0x1d2230, 0x10131b, 0x343c50]
        }
    }
}

private enum BronzeButtonRadiusKey: EnvironmentKey {
    static let defaultValue = BronzeTheme.buttonCornerRadius
}

private extension EnvironmentValues {
    var bronzeButtonRadius: CGFloat {
        get { self[BronzeButtonRadiusKey.self] }
        set { self[BronzeButtonRadiusKey.self] = newValue }
    }
}

struct BronzeDeckButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled
    @Environment(\.bronzeButtonRadius) private var cornerRadius
    var palette: BronzeDeckPalette = .bronze
    var selected = false
    var size: CGFloat = 12
    var textColor: Color? = nil
    var subtleTint: Color? = nil
    var backgroundOpacity: Double = 1
    /// Desenha este botão como no visual clássico.
    var classic = false
    func makeBody(configuration: Configuration) -> some View {
        let shape = RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
        let modern = BronzeTheme.modern && !classic && palette != .modOrange
        let paletteColors = classic ? palette.classicColors : palette.colors
        return configuration.label
            .font(.bronzeUI(size)).lineLimit(1).minimumScaleFactor(0.65)
            .foregroundStyle(textColor ?? (palette == .bronze || palette == .yellow || palette == .modOrange ? Color.black : Color.white))
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .padding(.horizontal, 3)
            .background {
                LinearGradient(colors: subtleTint.map { [$0.opacity(0.20), $0.opacity(0.08)] } ?? Array(paletteColors.prefix(2)),
                               startPoint: modern ? .top : .topLeading, endPoint: modern ? .bottom : .bottomTrailing)
                    .background(Color(bronzeHex: modern ? 0x151924 : 0x202020)).opacity(backgroundOpacity)
            }
            .clipShape(shape)
            .overlay(shape.stroke(selected ? .white : (palette == .bronze && !modern ? .clear
                : paletteColors[2].opacity(backgroundOpacity * (modern ? 0.45 : 1))), lineWidth: selected ? 2 : 1).allowsHitTesting(false))
            .overlay(shape.inset(by: 1).strokeBorder(.white.opacity(modern ? 0.10 : 0.06), lineWidth: 1).allowsHitTesting(false))
            .brightness(configuration.isPressed ? 0.15 : 0)
            .saturation(enabled ? 1 : 0).opacity(enabled ? 1 : 0.5)
    }
}

struct BronzeDeckSurface: ViewModifier {
    var radius: CGFloat = 5
    func body(content: Content) -> some View {
        if BronzeTheme.modern {
            content.background(BronzeTheme.playerPanel)
                .clipShape(RoundedRectangle(cornerRadius: radius + 5, style: .continuous))
                .overlay(RoundedRectangle(cornerRadius: radius + 5, style: .continuous)
                    .strokeBorder(BronzeTheme.panelBorder, lineWidth: 1).allowsHitTesting(false))
        } else {
            content.background(BronzeTheme.surface)
                .clipShape(RoundedRectangle(cornerRadius: radius))
        }
    }
}

private struct BronzeHeaderPanel: ViewModifier {
    static let controlHeight: CGFloat = 48

    func body(content: Content) -> some View {
        if BronzePlayerLayout.runsOnMac {
            content
                .environment(\.bronzeButtonRadius, 12)
                .padding(.horizontal, 10)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(BronzeTheme.playerPanel))
                .padding(.horizontal, 6)
                .frame(maxWidth: .infinity)
        } else {
            content
                .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(BronzeTheme.playerPanel))
        }
    }
}

/// Native counterpart of the original player: transport, mixer, eight modules and bank panel.
extension View {
    /// Some sem tirar o lugar (View do Config).
    func bronzeViewHidden(_ hidden: Bool) -> some View {
        opacity(hidden ? 0 : 1).allowsHitTesting(!hidden).accessibilityHidden(hidden)
    }
}

struct BronzeNativePlayerView<Pads: View>: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject private var appearance = BronzeAppearance.shared
    @ObservedObject var phoneLandscapeLayout: BronzePhoneLandscapeLayout
    @Environment(\.layoutDirection) private var layoutDirection
    let openModule: (Int) -> Void
    let openSound: (Int) -> Void
    let openPreset: (Int) -> Void
    let openTracks: () -> Void
    let openSettings: () -> Void
    @ViewBuilder let pads: () -> Pads
    @State private var showingPads = false
    @State private var favoriteModule: Int?
    @AppStorage("bronze.showKeyboard") private var showingKeyboard = false
    @State private var splitPlaylist = false
    // Segurar o Keyboard (iPad e Mac) abre e fecha os Pads + FX no lugar da
    // playlist lateral; o toque normal continua alternando Presets/Keyboard.
    @State private var splitPads = false
    // Long press (clique direito no Mac) na logo troca a própria logo pelo
    // display de acordes do MIDI 1; o toque normal continua igual.
    @AppStorage("bronze.chordDisplay") private var showChords = false
    @State private var showClick = false
    @State private var showMetronomeWarning = false
    @State private var showTempo = false
    @State private var learnTapTempo = false
    @State private var clearTapTempo = false
    @State private var showTrackPosition = false
    @State private var showConfigurationProgress = false
    @State private var tempoText = ""
    @State private var renameBank = false
    @State private var learnBank = false
    @State private var showSoloLearn = false
    @State private var bankName = ""
    @State private var bankToRename = 0
    @State private var bankAdvanced = false
    @State private var copiedBank: BronzeBankClipboard?
    @State private var confirmBankPaste = false
    @State private var copiedFrom: Int?
    @State private var selectedSlot: Int?
    @State private var copiedPreset: BronzePresetSlot?
    @State private var pasteTarget: Int?
    @State private var confirmPaste = false
    @State private var choosingPasteTarget = false
    // Módulos com os botões Oct virados para Trs (segurar Oct+/Oct- vira a página).
    @State private var transposePages: Set<Int> = []
    // Com a playlist lateral aberta, Mac e iPad escondem os botões internos
    // dos módulos (faixa, Oct/Trs, HLD/MOD) e compactam o cabeçalho.
    private var compressForPlaylist: Bool { splitPlaylist || splitPads }
    private var sidebarOpen: Bool { splitPlaylist || splitPads }
    private var padsSidebarAvailable: Bool { BronzePlayerLayout.runsOnMac || BronzePlayerLayout.runsOnIPad }
    private func toggleSplitPlaylist() { splitPads = false; splitPlaylist.toggle() }
    private func togglePadsSidebar() {
        guard padsSidebarAvailable else { return }
        if splitPads { splitPads = false; return }
        splitPlaylist = false
        if showingPads { togglePadsPage() }
        splitPads = true
    }
    private let busNames = ["Playlist", "Pads", "Efects", "Click", "Módulos"]
    private let busColors: [UInt32] = [0xff3b5c, 0x35d36f, 0xa855f7, 0x24b8ff, 0xff8a1f]

    var body: some View {
        GeometryReader { viewport in
            let safeArea = viewport.safeAreaInsets
            let transportPadding = transportInsets(for: safeArea)
            if let margins = phoneLandscapeMargins(for: safeArea) {
                deck(transportInsets: transportPadding)
                    .padding(.leading, margins.leading)
                    .padding(.trailing, margins.trailing)
                    .ignoresSafeArea(.container, edges: [.horizontal, .bottom])
            } else {
                deck(transportInsets: transportPadding)
                    .ignoresSafeArea(.container, edges: .bottom)
            }
        }
        // O teclado na tela (campos de nome nos modais) não pode redimensionar
        // a interface que fica por trás.
        .ignoresSafeArea(.keyboard)
        #if targetEnvironment(macCatalyst)
        .background(BronzeMacSidebarWindow(expanded: sidebarOpen))
        #if DEBUG
        .onReceive(NotificationCenter.default.publisher(for: BronzeMacSmoke.navigate)) { message in
            guard ProcessInfo.processInfo.environment["BRONZE_UI_TEST"] == "1" else { return }
            splitPlaylist = message.object as? String == "sidebar"
            splitPads = message.object as? String == "padsSidebar"
            showingPads = message.object as? String == "pads"
        }
        #endif
        #endif
        .task(id: model.isApplyingSnapshot) {
            showConfigurationProgress = false
            guard model.isApplyingSnapshot else { return }
            // A ready preset does not need a loading flash between two frames.
            do { try await Task.sleep(nanoseconds: 300_000_000) } catch { return }
            guard !Task.isCancelled, model.isApplyingSnapshot else { return }
            showConfigurationProgress = true
        }
        .alert("Metrônomo", isPresented: $showMetronomeWarning) {
            Button("OK", role: .cancel) { }
        } message: {
            Text(model.loopPlaylistSelected ? "Saia da playlist de loops para usar o metrônomo." : "Pare o loop para usar o metrônomo.")
        }
        .fullScreenCover(isPresented: $showClick) { Group {
            BronzeMetronomeDialog(model: model)
        }.bronzePhoneMargins() }
        .sheet(isPresented: $renameBank) { bankEditor }
        .onChange(of: model.presetBank) { _ in selectedSlot = nil; pasteTarget = nil }
        .fullScreenCover(isPresented: $showTrackPosition) { Group { BronzeNativeTrackPosition(model: model) }.bronzePhoneMargins() }
        .fullScreenCover(item: $model.recordingToName) { pending in
            BronzeRecordingNameDialog(model: model, pending: pending, name: model.nextRecordingName)
        }
        .sheet(isPresented: $showTempo) {
            BronzeNativeModal(title: "BPM") {
                VStack(spacing: 12) {
                    TextField("BPM", text: $tempoText).keyboardType(.decimalPad).textFieldStyle(BronzeNativeFieldStyle())
                    Text("60 a 300 BPM").font(.bronzeUI(12))
                    HStack {
                        Button("Learn CC · Tap Tempo") { learnTapTempo = true }
                        Button("Clean") { clearTapTempo = true }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: 44)
                    Button("Salvar") {
                        if let value = editedTempo { model.setTempo(value); showTempo = false }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: 44).disabled(editedTempo == nil)
                }.padding(20)
            }
            .fullScreenCover(isPresented: $learnTapTempo) { Group { BronzeMIDILearnDialog(model: model, target: "tap") }.bronzePhoneMargins() }
            .alert("Limpar mapeamento?", isPresented: $clearTapTempo) {
                Button("Cancelar", role: .cancel) {}
                Button("Limpar", role: .destructive) { model.clearMIDIMapping("tap") }
            }
        }
        .alert("Substituir este preset?", isPresented: $confirmPaste) {
            Button("Cancelar", role: .cancel) { pasteTarget = nil }
            Button("Colar", role: .destructive) { paste() }
        } message: { Text("O preset copiado será salvo na posição selecionada.") }
    }

    private var editedTempo: Double? {
        guard let value = Double(tempoText.trimmingCharacters(in: .whitespacesAndNewlines)
            .replacingOccurrences(of: ",", with: ".")), (60...300).contains(value) else { return nil }
        return value
    }

    private func phoneLandscapeMargins(for safeArea: EdgeInsets) -> EdgeInsets? {
        phoneLandscapeLayout.margins(for: safeArea, layoutDirection: layoutDirection)
    }

    private func transportInsets(for safeArea: EdgeInsets) -> EdgeInsets {
        #if targetEnvironment(macCatalyst)
        return EdgeInsets(top: 3, leading: 1, bottom: 0, trailing: 1)
        #else
        // Home-button screens have no bottom or lateral hardware inset. A rounded
        // iPad can report only a bottom inset even when used in landscape.
        guard safeArea.bottom > 0 || safeArea.leading > 0 || safeArea.trailing > 0 else { return EdgeInsets() }
        return EdgeInsets(top: max(0, 3 - safeArea.top),
                         leading: sidebarOpen ? 0 : max(0, 10 - safeArea.leading),
                         bottom: 0, trailing: max(0, 10 - safeArea.trailing))
        #endif
    }

    private func deck(transportInsets: EdgeInsets) -> some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 500
            let gap: CGFloat = 2
            let panelWidth = sidebarOpen ? max(0, geometry.size.width * 0.70 - gap) : geometry.size.width
            HStack(spacing: gap) {
                if splitPlaylist {
                    BronzeNativePlaylistSidebar(model: model)
                        .frame(width: geometry.size.width * 0.30).modifier(BronzeDeckSurface())
                } else if splitPads {
                    BronzePadsFXSidebar(model: model)
                        .frame(width: geometry.size.width * 0.30).modifier(BronzeDeckSurface())
                }
                VStack(spacing: gap) {
                    transport(compact: compact || compressForPlaylist, width: panelWidth)
                        .padding(transportInsets)
                        .frame(height: transportHeight(compact: compact, height: geometry.size.height))
                    performanceContent(compact: compact, width: panelWidth, height: geometry.size.height)
                        .padding(.horizontal, 1)
                }
            }
            .padding(.bottom, 1)
            .font(.bronzeUI(compact ? 10 : 12))
            .background(BronzeAppearanceBackground())
            .disabled(model.backupBusy)
            .overlay(alignment: .bottom) {
                if model.isApplyingSnapshot && showConfigurationProgress { ProgressView("Carregando configuração…").padding(8).background(.black.opacity(0.9)).clipShape(Capsule()) }
            }
        }
    }

    private var bankEditor: some View {
        BronzeNativeModal(title: "Banco " + model.presetBankName(bankToRename), scrollable: false) {
            ScrollView {
                VStack(spacing: 10) {
                    TextField("Nome", text: $bankName).textFieldStyle(BronzeNativeFieldStyle())
                    HStack {
                        Button("Learn CC") { learnBank = true }
                            .fullScreenCover(isPresented: $learnBank) { Group {
                                BronzeMIDILearnDialog(model: model, target: "bank:\(bankToRename)")
                            }.bronzePhoneMargins() }
                        Button("Advanced") { bankAdvanced.toggle() }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .bronze)).frame(height: 38)
                    if bankAdvanced {
                        Picker("Modo dos faders", selection: Binding(get: { model.bankFaders(bankToRename).mode },
                            set: { model.setBankFaderMode($0, bank: bankToRename) })) {
                            ForEach(BronzeBankFaderMode.allCases, id: \.self) { Text($0.label).tag($0) }
                        }.pickerStyle(.segmented)
                    }
                    HStack {
                        Button("Copiar banco") {
                            if let copy = model.copyBank(bankToRename) { copiedBank = copy; renameBank = false }
                        }
                        Button("Colar banco") { confirmBankPaste = true }
                            .disabled(copiedBank == nil || copiedBank?.source == bankToRename)
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: 38)
                    BronzePresetTransferControls(model: model, target: .bank(bankToRename))
                    Button("Salvar") {
                        model.renamePresetBank(bankToRename, name: bankName)
                        renameBank = false
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: 38)
                }.padding(12)
            }
        }
        // Importar banco: the field shows the imported name, so Salvar keeps it.
        .onChange(of: model.presetBankName(bankToRename)) { bankName = $0 }
        .alert("Substituir os presets do banco \(model.presetBankName(bankToRename))?", isPresented: $confirmBankPaste) {
            Button("Cancelar", role: .cancel) {}
            Button("Colar banco", role: .destructive) {
                if let copiedBank { model.pasteBank(copiedBank, at: bankToRename) }
                renameBank = false
            }
        }
    }

    private func performanceContent(compact: Bool, width: CGFloat, height: CGFloat) -> some View {
        let headerHeight = mixerHeaderHeight(compact: compact, height: height)
        return VStack(spacing: 2) {
            mixerHeader(compact: compact, width: width, height: headerHeight).frame(height: headerHeight)
            if showingPads {
                pads().frame(maxHeight: .infinity)
            } else {
                HStack(spacing: 2) {
                    ForEach(BronzePlayerLayout.moduleIDs, id: \.self) { index in
                        module(index, compact: compact)
                        if index != BronzePlayerLayout.moduleIDs.last {
                            GeometryReader { gap in
                                Rectangle().fill(Color.bronze)
                                    .frame(height: gap.size.height * 0.64)
                                    .frame(maxHeight: .infinity, alignment: .center)
                            }
                            .frame(width: 1)
                            .allowsHitTesting(false).accessibilityHidden(true)
                        }
                    }
                }.frame(maxHeight: .infinity).allowsHitTesting(!model.isApplyingSnapshot)
                presetPanel(compact: compact)
                    .frame(height: presetPanelHeight(compact: compact, height: height))
            }
        }
    }

    private func presetPanelHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if BronzePlayerLayout.runsOnMac {
            return min(210, max(96, height * 0.23))
        }
        return compact ? 106 : min(172, height * 0.21)
    }

    private func transportHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if BronzePlayerLayout.runsOnMac { return min(68, max(56, height * 0.08)) }
        return compact ? 32 : 47
    }

    private func mixerHeaderHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if BronzePlayerLayout.runsOnMac { return min(84, max(68, height * 0.095)) }
        return compact ? 44 : 62
    }

    private func transportControlFont(compact: Bool) -> CGFloat {
        if BronzePlayerLayout.runsOnMac { return compact ? 14 : 17 }
        return compact ? 7 : 9
    }

    private func transportButtonWidth(compact: Bool, width: CGFloat) -> CGFloat {
        if BronzePlayerLayout.runsOnMac { return min(88, max(48, width * 0.054)) }
        return compact ? 35 : 48
    }

    private func transport(compact: Bool, width: CGFloat) -> some View {
        let onMac = BronzePlayerLayout.runsOnMac
        let onIPad = BronzePlayerLayout.runsOnIPad
        let buttonWidth = transportButtonWidth(compact: compact, width: width)
        let logoWidth: CGFloat = onMac ? 40 : (compact ? 23 : 32)
        let brandWidth: CGFloat = onMac ? min(172, max(144, width * 0.135)) : (compact ? 138 : (onIPad ? 154 : 176))
        return HStack(spacing: onMac ? 8 : 2) {
            HStack(spacing: 4) {
                if showChords {
                    // A própria área da logo vira o display dos acordes do MIDI 1.
                    BronzeLiveContent(source: model.chordDisplay) { chord in
                        Text(chord.isEmpty ? "–" : chord).font(.bronzeUI(onMac ? 24 : (compact ? 16 : 22))).lineLimit(1)
                            .minimumScaleFactor(0.5).foregroundStyle(Color.bronzeLight)
                            .frame(maxWidth: .infinity)
                    }
                } else {
                    Image("BronzeBrand").resizable().scaledToFit().frame(width: logoWidth)
                    (Text("Bronze").foregroundColor(.bronzeLight) + Text(" Keys").foregroundColor(.white))
                        .font(.bronzeUI(onMac ? 17 : (compact ? 12 : 16)))
                }
            }
                .padding(5).frame(width: brandWidth).frame(maxHeight: .infinity)
                .contentShape(Rectangle())
                .bronzeTapHold(tap: { toggleSplitPlaylist() }, hold: { showChords.toggle() })
                .accessibilityElement(children: .ignore)
                .accessibilityAddTraits(.isButton).accessibilityLabel(showChords ? "Display de acordes" : "Bronze Keys")
                .accessibilityIdentifier("bronze.logo")
                .accessibilityAction(named: "Mostrar ou ocultar playlist lateral") { toggleSplitPlaylist() }
                .accessibilityAction(named: showChords ? "Mostrar a logo" : "Mostrar acordes do MIDI 1") { showChords.toggle() }
            transportMedia(compact: compact)
                .frame(maxWidth: .infinity)
            if !compressForPlaylist {
                HStack(spacing: onMac ? 5 : 3) {
                    pitchControls(compact: compact, buttonWidth: compact && !onMac && !onIPad ? 60 : buttonWidth)
                    Button("PANIC") { model.panic() }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .red, size: transportControlFont(compact: compact), backgroundOpacity: 0.55))
                        .frame(width: buttonWidth)
                // No celular os botões usam quase toda a altura do transporte.
                }.padding(onMac ? 0 : (BronzePlayerLayout.compactPhone(compact) ? 1 : 5))
            }
            HStack(spacing: onMac ? 6 : 2) {
                #if targetEnvironment(macCatalyst)
                transportUsage("CPU", percent: model.cpuPercent, compact: compact)
                #endif
                transportUsage("RAM", percent: model.memoryPercent, compact: compact)
            }.padding(onMac ? 0 : 3)
        }
        .frame(height: onMac ? BronzeHeaderPanel.controlHeight : nil)
        .modifier(BronzeHeaderPanel())
    }

    @ViewBuilder private func transportMedia(compact: Bool) -> some View {
        let onMac = BronzePlayerLayout.runsOnMac
        let musicFont: CGFloat = onMac ? 17 : (compact ? 8 : 10)
        let shape = RoundedRectangle(cornerRadius: onMac ? 13 : 8, style: .continuous)
        // No celular Play e REC têm o mesmo tamanho dos botões OCT/TRS do transporte.
        let onPhone = !onMac && !BronzePlayerLayout.runsOnIPad
        let deckWidth: CGFloat = onMac ? 55 : (onPhone ? (compact ? 60 : 48) : (compact ? 34 : 44))
        if let name = model.catalogDownloadName {
            VStack(spacing: compact ? 2 : 4) {
                HStack(spacing: 4) {
                    Image(systemName: "arrow.down.circle")
                    Text(name).lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                    Text("\(min(model.catalogDownloadTotal, model.catalogDownloadCompleted + 1))/\(model.catalogDownloadTotal)")
                        .fixedSize()
                    Text(model.catalogDownloadInstalling ? "Salvando…" : model.catalogDownloadProgress.fraction.map { "\(Int($0 * 100))%" } ?? "…")
                        .fixedSize()
                }.font(.bronzeUI(compact ? 8 : 10))
                ProgressView(value: model.catalogDownloadProgress.fraction).progressViewStyle(.linear).tint(.green)
            }.padding(.horizontal, 7).frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(Color(bronzeHex: 0x153323)).clipShape(shape)
                .accessibilityElement(children: .combine).accessibilityIdentifier("bronze.transport.download")
        } else {
            HStack(spacing: onMac ? 8 : 4) {
                // Clique direito (Mac) ou toque longo (iPad) abre o Learn do Play / Stop, mesmo sem música.
                Button(model.loopPlaying ? "Stop" : "Play") { model.toggleLoopPlayback() }
                    .buttonStyle(BronzeDeckButtonStyle(palette: model.loopPlaying ? .red : .green, size: onMac ? 14 : (compact ? 9 : 11)))
                    .disabled(model.selectedLoop == nil || model.loadingLoop)
                    .modifier(BronzeLearnOnHold(model: model, target: "transport", tapAction: {
                        if model.selectedLoop != nil && !model.loadingLoop { model.toggleLoopPlayback() }
                    }))
                    .frame(width: deckWidth)
                HStack(spacing: 4) {
                    if let name = model.selectedLoop?.name {
                        Text(name).font(.bronzeUI(musicFont)).lineLimit(1).frame(maxWidth: .infinity, alignment: onMac ? .leading : .center)
                    } else {
                        Text(onMac ? "Selecionar música" : "Nenhuma música selecionada").font(.bronzeUI(musicFont)).lineLimit(1)
                            .frame(maxWidth: .infinity, alignment: onMac ? .leading : .center)
                    }
                    BronzeLiveContent(source: model.trackClock) { Text(remainingTime(at: $0)) }
                        .font(.bronzeUI(musicFont)).monospacedDigit().foregroundStyle(.white).fixedSize()
                }.frame(maxWidth: .infinity, maxHeight: .infinity).contentShape(Rectangle())
                #if targetEnvironment(macCatalyst)
                    .onTapGesture { openTracks() }
                #else
                    .bronzeTapHold(tap: { openTracks() }, hold: { showTrackPosition = true })
                #endif
                    .accessibilityLabel("Abrir playlist")
                    .accessibilityAction(named: "Abrir posição da música") { showTrackPosition = true }
                // REC na direita, depois do tempo da música.
                BronzeRecSlot(model: model, account: model.account, size: onMac ? 14 : (compact ? 9 : 11),
                              width: deckWidth)
            }.padding(onPhone ? 1 : 5).padding(.trailing, onMac ? 5 : 0)
                // Rec armado: o transporte sai do roxo para o vermelho.
                .background(model.recording ? BronzeTheme.recordingBackground : BronzeTheme.musicBackground)
                .animation(.easeInOut(duration: 0.2), value: model.recording)
                #if targetEnvironment(macCatalyst)
                .background(BronzeTransportSecondaryClick { showTrackPosition = true })
                #endif
                .overlay(alignment: .bottomLeading) { GeometryReader { proxy in
                    BronzeLiveContent(source: model.trackClock) { position in
                        Color.pink.frame(width: proxy.size.width * min(1, position / max(1, model.loopDuration)), height: 2).frame(maxHeight: .infinity, alignment: .bottom)
                    }
                }.allowsHitTesting(false) }
                .clipShape(shape)
                .overlay(shape.strokeBorder(Color(bronzeHex: 0xff3b5c).opacity(onMac ? 0.42 : 0.7)).allowsHitTesting(false))
        }
    }

    private var transportTimeSignature: some View {
        HStack(spacing: 0) {
            signatureMenu("Numerador", value: model.timeSignatureNumerator, choices: 1...16) {
                model.setTimeSignature(numerator: $0, denominator: model.timeSignatureDenominator)
            }
            Text("/").font(.bronzeUI(14)).foregroundStyle(.secondary).padding(.top, 14)
                .accessibilityHidden(true)
            signatureMenu("Denominador", value: model.timeSignatureDenominator, choices: [2, 4, 8, 16]) {
                model.setTimeSignature(numerator: model.timeSignatureNumerator, denominator: $0)
            }
        }
        .overlay(alignment: .top) {
            Text("Compasso").font(.bronzeUI(12)).foregroundStyle(Color.bronzeLight)
                .padding(.top, 3).allowsHitTesting(false).accessibilityHidden(true)
        }
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(.black.opacity(0.3)))
    }

    private func signatureMenu<Choices: RandomAccessCollection>(_ name: String, value: Int, choices: Choices,
                                                                 select: @escaping (Int) -> Void) -> some View where Choices.Element == Int {
        Menu {
            Picker(name, selection: Binding(get: { value }, set: select)) {
                ForEach(choices, id: \.self) { choice in Text(verbatim: "\(choice)").tag(choice) }
            }.pickerStyle(.inline)
        } label: {
            HStack(spacing: 4) {
                Text(verbatim: "\(value)").font(.bronzeUI(16)).monospacedDigit()
                Image(systemName: "chevron.down").font(.system(size: 7, weight: .bold))
            }
            .padding(.top, 14)
            .frame(maxWidth: .infinity, maxHeight: .infinity).contentShape(Rectangle())
        }
        .menuIndicator(.hidden).buttonStyle(.plain).foregroundStyle(.white)
        .accessibilityLabel("\(name) do compasso").accessibilityValue("\(value)")
    }

    private func transportUsage(_ title: String, percent: Int?, compact: Bool) -> some View {
        VStack(spacing: 3) {
            Text(title).foregroundStyle(Color.bronzeLight)
            Text(percent.map { "\($0)%" } ?? "--").foregroundStyle(.white)
        }
        .font(.bronzeUI(BronzePlayerLayout.runsOnMac ? 11 : (compact ? 7 : 9)))
        .frame(width: BronzePlayerLayout.runsOnMac ? 37 : (compact ? 34 : 49))
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier(title == "CPU" ? "bronze.cpu" : "bronze.memory")
    }

    private func remainingTime(at position: Double) -> String {
        let seconds = max(0, Int(model.loopDuration - position))
        return String(format: "%02d:%02d", seconds / 60, seconds % 60)
    }

    private func pitchButton(octave: Bool, direction: Int, compact: Bool) -> some View {
        let value = octave ? model.mixer.octave : model.mixer.transpose
        return Button("\(octave ? "OCT" : "TRS") \(direction < 0 ? "−" : "+")\(value * direction > 0 ? "\(abs(value))" : "")") {
            model.shiftGlobalPitch(octave: octave ? direction : 0, transpose: octave ? 0 : direction)
        }.buttonStyle(BronzeDeckButtonStyle(palette: value * direction > 0 ? .green : .grey, selected: value * direction > 0, size: transportControlFont(compact: compact), backgroundOpacity: 0.55))
    }

    private func pitchControls(compact: Bool, buttonWidth: CGFloat) -> some View {
        ForEach(0..<4, id: \.self) { index in
            pitchButton(octave: index < 2, direction: index.isMultiple(of: 2) ? -1 : 1, compact: compact)
                .frame(width: buttonWidth)
        }
    }

    private func stereoButton(compact: Bool, buttonWidth: CGFloat) -> some View {
        Button(model.mixer.mono ? "MONO" : "STEREO") { model.toggleGlobalMono() }
            .buttonStyle(BronzeDeckButtonStyle(palette: model.mixer.mono ? .green : .grey, selected: model.mixer.mono, size: transportControlFont(compact: compact), backgroundOpacity: 0.55))
            .frame(width: buttonWidth)
    }

    private var settingsButton: some View {
        Button(action: openSettings) { Image(systemName: "gearshape") }
            .accessibilityLabel("Settings do aplicativo")
            .buttonStyle(BronzeDeckButtonStyle(palette: .modOrange, size: 17))
    }

    private func keyboardTap() { showingKeyboard.toggle() }

    private func togglePadsPage() {
        // Com os Pads + FX na lateral, o botão FX fecha a lateral e abre a página cheia.
        if splitPads { splitPads = false }
        showingPads.toggle()
        model.page = showingPads ? .pads : .modules
    }

    private func mixerHeader(compact: Bool, width: CGFloat, height: CGFloat) -> some View {
        let onMac = BronzePlayerLayout.runsOnMac
        let controlHeight = onMac ? BronzeHeaderPanel.controlHeight : height - (compact ? 6 : 10)
        let controlSpacing: CGFloat = compact || compressForPlaylist ? 5 : (onMac ? min(12, width * 0.006) : 8)
        let signatureWidth: CGFloat = onMac ? min(164, max(116, width * 0.088))
            : (compact ? 88 : min(144, max(110, width * 0.125)))
        #if targetEnvironment(macCatalyst)
        let dialSide = min(57, max(35, min(height * 0.59, width * 0.043)))
        #else
        let dialSide: CGFloat = compact ? 24 : 34
        #endif
        return HStack(spacing: onMac ? 0 : controlSpacing) {
            Button(compressForPlaylist ? "FX" : showingPads ? "Módulos" : "Pads - Efects") { togglePadsPage() }
                .buttonStyle(BronzeDeckButtonStyle(palette: .modOrange, selected: showingPads, size: onMac ? 17 : (compressForPlaylist ? (compact ? 15 : 20) : BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 13))))
                // Toque longo (clique direito no Mac) abre o mapeamento MIDI do SOLO dos módulos.
                .bronzeTapHold(tap: { togglePadsPage() }, hold: { showSoloLearn = true })
                .frame(width: compressForPlaylist ? (compact ? 36 : 52) : onMac ? 150 : (compact ? 90 : 132), height: controlHeight)
                .accessibilityLabel(showingPads ? "Voltar aos módulos" : "Abrir Pads e Effects")
                .accessibilityAction(named: "Mapear SOLO dos módulos") { showSoloLearn = true }
                .accessibilityIdentifier("bronze.pads.toggle")
                .fullScreenCover(isPresented: $showSoloLearn) { Group { BronzeModuleSoloLearnDialog(model: model) }.bronzePhoneMargins() }
            if onMac { Spacer(minLength: controlSpacing) }
            if !compressForPlaylist {
                stereoButton(compact: compact, buttonWidth: transportButtonWidth(compact: compact, width: width))
                    .frame(height: controlHeight)
                if onMac { Spacer(minLength: controlSpacing) }
            }
            if onMac {
                ForEach(busNames.indices, id: \.self) { bus in
                    if bus != busNames.startIndex { Spacer(minLength: controlSpacing) }
                    mixerBus(bus, compact: compact, dialSide: dialSide)
                        .fixedSize(horizontal: true, vertical: false)
                }
                Spacer(minLength: controlSpacing)
            } else {
                HStack(spacing: compact ? 3 : 5) {
                    ForEach(busNames.indices, id: \.self) { bus in
                        mixerBus(bus, compact: compact, dialSide: dialSide)
                    }
                }.frame(maxWidth: .infinity)
            }
            transportTimeSignature
                .frame(width: signatureWidth, height: controlHeight)
            if onMac { Spacer(minLength: controlSpacing) }
            Button { requestMetronome() } label: { Image(systemName: "metronome") }
                .buttonStyle(BronzeDeckButtonStyle(palette: model.metronomeEnabled ? .green : .cyan, selected: model.metronomeEnabled, size: 24))
                .frame(width: onMac ? controlHeight : (compact ? 36 : 52), height: controlHeight)
                .bronzeTapHold(tap: { requestMetronome() }, hold: { showClick = true })
                .saturation(model.loopPlaylistSelected || (model.loopPlaying && model.selectedLoop?.isLoop == true) ? 0 : 1)
                .accessibilityIdentifier("bronze.metronome").accessibilityValue(model.metronomeEnabled ? "Ligado" : "Desligado")
            if onMac { Spacer(minLength: controlSpacing) }
            HStack(spacing: 4) {
                Button("−") { model.setTempo(model.tempo - 0.5) }.buttonStyle(BronzeDeckButtonStyle(palette: .grey, size: 18)).frame(width: onMac ? controlHeight : (compact ? 25 : 34))
                Button { model.tapTempo() } label: {
                    VStack(spacing: 0) { Text(String(format: model.tempo.truncatingRemainder(dividingBy: 1) == 0 ? "%.0f" : "%.1f", model.tempo)).font(.bronzeUI(onMac ? 25 : (compact ? 19 : 26))); Text("BPM").font(.bronzeUI(9)) }
                }.buttonStyle(BronzeDeckButtonStyle(palette: .modOrange)).frame(width: compact ? 57 : 78).accessibilityLabel("Tap tempo")
                    .bronzeTapHold(tap: { model.tapTempo() }, hold: { tempoText = String(format: "%.1f", model.tempo); showTempo = true })
                Button("+") { model.setTempo(model.tempo + 0.5) }.buttonStyle(BronzeDeckButtonStyle(palette: .grey, size: 18)).frame(width: onMac ? controlHeight : (compact ? 25 : 34))
                settingsButton.frame(width: onMac ? controlHeight : (compact ? 30 : 40))
            }.frame(height: controlHeight)
        }.padding(.horizontal, onMac ? 0 : 8).modifier(BronzeHeaderPanel())
    }

    private func requestMetronome() {
        if model.loopPlaylistSelected || (model.loopPlaying && model.selectedLoop?.isLoop == true) {
            showMetronomeWarning = true
        } else { model.toggleMetronome() }
    }

    @ViewBuilder private func mixerBus(_ bus: Int, compact: Bool, dialSide: CGFloat) -> some View {
        let title = Text(busNames[bus]).font(.bronzeUI(BronzePlayerLayout.runsOnMac ? 12 : (compact ? 8 : 10))).foregroundStyle(.white)
            .lineLimit(1).minimumScaleFactor(0.85)
        let value = Text(model.mixer.levels[bus] <= 0 ? "−∞ dB" : String(format: "%.1f dB", -90 + model.mixer.levels[bus] * 90))
            .font(.bronzeUI(BronzePlayerLayout.runsOnMac ? 10 : (compact ? 5 : 8))).foregroundStyle(Color(bronzeHex: busColors[bus])).lineLimit(1)
        let controls = HStack(spacing: compact ? 2 : 4) {
            BronzeDial(value: Binding(get: { model.mixer.levels[bus] }, set: { model.setMixerLevel(bus, value: $0) }),
                tint: Color(bronzeHex: busColors[bus]), label: "Volume \(busNames[bus])",
                displayValue: model.mixer.levels[bus] <= 0 ? "−∞ dB" : String(format: "%.1f dB", -90 + model.mixer.levels[bus] * 90), step: 1.0 / 90)
                .frame(width: dialSide, height: dialSide)
                .modifier(BronzeConfigLearn(model: model, target: "output:\(bus)"))
                .opacity(model.mixer.enabled[bus] ? 1 : 0.35)
            BronzeLiveContent(source: model.outputLevels[bus]) { BronzeMiniMeter(level: $0) }.frame(width: compact ? 5 : 7, height: min(dialSide, 38))
        }
        VStack(spacing: 1) { title; controls; value }.frame(maxWidth: .infinity)
    }

    private func module(_ index: Int, compact: Bool) -> some View {
        let available = model.moduleIsAvailable(index)
        let config = model.modulePerformance[index]
        let drummer = model.isDrummer(index)
        let sound = index == 6 ? "Organ" : index == 7 ? BronzeSynth.displayName : drummer ? BronzeNativeAppModel.drummerName : model.moduleSoundFonts[index]?.name ?? "+"
        let soundColors = BronzeDeckPalette.green.classicColors
        // Com timbre, o botão fica na mesma cor do timbre dentro da biblioteca (User: roxo).
        let soundTint: UInt32? = drummer ? BronzeNativeAppModel.drummerColor : index == 6 || index == 7 || model.moduleSoundFonts[index] == nil ? nil
            : model.catalogSound(forModule: index)?.color ?? 0x7254bb
        let soundShape = RoundedRectangle(cornerRadius: 7, style: .continuous)
        let headerFont = BronzePlayerLayout.performanceButtonFontSize(compact ? 9 : 12)
        let basePairSpacing: CGFloat = compact ? 4 : 9
        let pairSpacing = BronzePlayerLayout.runsOnMac || BronzePlayerLayout.runsOnIPad ? 2 * basePairSpacing + 1 : basePairSpacing
        return VStack(spacing: compact ? 3 : 6) {
            Text("\(BronzePlayerLayout.moduleNumber(index))").font(.bronzeUI(compact ? 10 : 14)).foregroundStyle(Color(bronzeHex: 0xd7dce5))
            Button("Settings") { openModule(index) }
                .buttonStyle(BronzeDeckButtonStyle(palette: .modOrange, size: headerFont, classic: true))
                .environment(\.bronzeButtonRadius, 7)
                // Toque longo (clique direito no Mac) salva o módulo em Favorites.
                .bronzeTapHold(tap: { openModule(index) }, hold: {
                    if BronzePlayerLayout.isNormal(index) { favoriteModule = index }
                })
                .frame(height: compact ? 25 : 37)
                .fullScreenCover(isPresented: Binding(get: { favoriteModule == index }, set: { if !$0 { favoriteModule = nil } })) {
                    Group { BronzeModuleFavoriteDialog(model: model, moduleIndex: index) }.bronzePhoneMargins()
                }
            Text(sound).font(.bronzeUI(sound == "+" ? 24 : BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 12)))
                .lineLimit(BronzePlayerLayout.runsOnMac ? 2 : 1).multilineTextAlignment(.center)
                .minimumScaleFactor(BronzePlayerLayout.runsOnMac ? 0.8 : 0.6)
                .foregroundStyle(Color.black)
                .padding(.horizontal, BronzePlayerLayout.runsOnMac ? 4 : 0)
                .frame(maxWidth: .infinity).frame(height: compact ? 26 : 37)
                .background(Group {
                    // Degradê sutil: o nome do timbre continua legível.
                    if let soundTint {
                        ZStack {
                            Color(bronzeHex: soundTint)
                            LinearGradient(colors: [.white.opacity(0.12), .black.opacity(0.14)], startPoint: .top, endPoint: .bottom)
                        }
                    } else {
                        LinearGradient(colors: Array(soundColors.prefix(2)), startPoint: .top, endPoint: .bottom)
                    }
                })
                .clipShape(soundShape)
                .overlay(soundShape.stroke(soundTint.map { Color(bronzeHex: $0) } ?? soundColors[2]))
                .bronzeTapHold(tap: { openSound(index) }, hold: { model.toggleModuleSolo(index) })
                .accessibilityIdentifier("bronze.sound.\(index)")
                .accessibilityAddTraits(.isButton).accessibilityLabel("Timbre do módulo \(BronzePlayerLayout.moduleNumber(index)): \(sound)")
                .accessibilityAction { openSound(index) }
                .accessibilityAction(named: "Solo") { model.toggleModuleSolo(index) }
            HStack(spacing: 4) {
                VStack(spacing: compact ? 3 : 6) {
                    BronzeLiveContent(source: model.liveFaders[index]) { fader in
                        BronzeModuleFader(value: Binding(get: { fader }, set: { model.setModuleFader(index, value: $0) }), level: model.moduleLevels[index], label: "Volume do módulo \(BronzePlayerLayout.moduleNumber(index))")
                    }
                        .modifier(BronzeLearnOnHold(model: model, target: "fader:\(index)"))
                    Button(model.moduleReceivesNotes(index) ? "ON" : "OFF") { model.toggleModuleEnabled(index) }
                        .buttonStyle(BronzeDeckButtonStyle(palette: model.moduleReceivesNotes(index) ? .green : .music, size: BronzePlayerLayout.performanceButtonFontSize(compact ? 8 : 11)))
                        .frame(height: compact ? 23 : 31)
                        .modifier(BronzeLearnOnHold(model: model, target: "on:\(index)", tapAction: { model.toggleModuleEnabled(index) }))
                }.frame(maxWidth: .infinity)
                if !compressForPlaylist {
                    VStack(spacing: pairSpacing) {
                        // View do Config: botão desmarcado some, mas o lugar dele continua.
                        modulePair {
                            rangeButton(index, low: true, note: config.lowNote, compact: compact).bronzeViewHidden(!appearance.moduleView.keyRange)
                            rangeButton(index, low: false, note: config.highNote, compact: compact).bronzeViewHidden(!appearance.moduleView.keyRange)
                        }
                        modulePair {
                            pitchAction(index, up: true, config: config, compact: compact).bronzeViewHidden(!appearance.moduleView.octave)
                            pitchAction(index, up: false, config: config, compact: compact).bronzeViewHidden(!appearance.moduleView.octave)
                        }
                        modulePair {
                            moduleAction("HLD", active: config.sustain, compact: compact) { edit(index) { $0.sustain.toggle() } }
                                .bronzeViewHidden(!appearance.moduleView.hold)
                            moduleAction("MOD", active: config.modulation, compact: compact) { edit(index) { $0.modulation.toggle() } }
                                .bronzeViewHidden(!appearance.moduleView.modulation)
                        }
                    }.frame(maxWidth: .infinity)
                }
            }.frame(maxHeight: .infinity)
            // Botões pequenos do módulo (ON, faixa, Oct/Trs, HLD/MOD): cantos menos redondos.
            .environment(\.bronzeButtonRadius, 4)
        }
            .padding(.horizontal, compact ? 5 : 10)
            .padding(.top, compact ? 5 : 10)
            .padding(.bottom, BronzePlayerLayout.compactPhone(compact) ? 2 : (compact ? 5 : 10))
            .frame(maxWidth: BronzePlayerLayout.runsOnMac ? 212 : .infinity)
            .background { BronzeModulePanelFill(radius: compact ? 10 : 14) }
            .saturation(available && (model.soloModule == nil || model.soloModule == index) ? 1 : 0)
            .opacity(available ? 1 : 0.58)
            .disabled(!available)
            .allowsHitTesting(available)
            .padding(.horizontal, BronzePlayerLayout.runsOnMac ? 10 : 0)
            .frame(minWidth: 0, maxWidth: .infinity)
    }

    private func modulePair<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        VStack(spacing: 4, content: content)
    }

    private func moduleAction(_ name: String, active: Bool, compact: Bool, action: @escaping () -> Void) -> some View {
        Button(name, action: action).buttonStyle(BronzeDeckButtonStyle(palette: active ? .green : (name == "HLD" || name == "MOD" ? .red : .dark), size: BronzePlayerLayout.performanceButtonFontSize(compact ? 7 : 9)))
    }

    // Oct+/Oct-: tocar muda a oitava; segurar qualquer um dos dois vira a página
    // para Trs+/Trs- (transposição em semitons, -12...+12) e segurar de novo volta.
    private func pitchAction(_ index: Int, up: Bool, config: BronzeModulePerformance, compact: Bool) -> some View {
        let transpose = transposePages.contains(index)
        let value = transpose ? config.transposeValue : config.octave
        let active = up ? value > 0 : value < 0
        let name = "\(transpose ? "TRS" : "OCT") \(up ? "+" : "−")\(transpose && active ? "\(abs(value))" : "")"
        let step = {
            edit(index) {
                if transpose { $0.setTranspose($0.transposeValue + (up ? 1 : -1)) }
                else { $0.octave = up ? min(3, $0.octave + 1) : max(-3, $0.octave - 1) }
            }
        }
        return moduleAction(name, active: active, compact: compact, action: step)
            .bronzeTapHold(tap: step, hold: {
                if transposePages.contains(index) { transposePages.remove(index) } else { transposePages.insert(index) }
            })
            .accessibilityLabel("\(transpose ? "Transpose" : "Oitava") \(up ? "acima" : "abaixo") do módulo \(BronzePlayerLayout.moduleNumber(index)). Segure para \(transpose ? "voltar para Oct" : "trocar para Trs").")
            .accessibilityIdentifier("bronze.module.\(index).\(transpose ? "trs" : "oct").\(up ? "up" : "down")")
    }

    private func rangeButton(_ index: Int, low: Bool, note: Int, compact: Bool) -> some View {
        let learning = model.rangeLearnModule == index && model.rangeLearnLow == low
        let name = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][note % 12] + "\(note / 12 - 2)"
        // Clique direito (Mac) ou toque longo (iPad): a faixa volta para A-1..C7.
        return moduleAction(learning ? "…" : name, active: learning, compact: compact) { model.learnRange(module: index, low: low) }
            .bronzeTapHold(tap: { model.learnRange(module: index, low: low) }, hold: { model.resetRange(module: index) })
            .accessibilityLabel("\(low ? "Nota inicial" : "Nota final") do módulo \(BronzePlayerLayout.moduleNumber(index)): \(name). Toque uma nota para definir.")
            .accessibilityAction(named: "Voltar para A-1 a C7") { model.resetRange(module: index) }
    }

    private func edit(_ index: Int, change: (inout BronzeModulePerformance) -> Void) {
        var config = model.modulePerformance[index]; change(&config); model.setPerformance(config, moduleIndex: index)
    }

    private func presetPanel(compact: Bool) -> some View {
        let phone = BronzePlayerLayout.compactPhone(compact)
        return VStack(spacing: phone ? 3 : (compact ? 4 : 7)) {
            HStack(spacing: 5) {
                Button(copiedPreset == nil ? "Copy" : "Paste") {
                    if copiedPreset == nil {
                        if let index = model.activePreset, index / 16 == model.presetBank,
                           let snapshot = model.copyPreset(at: index) {
                            copiedPreset = snapshot
                            copiedFrom = index
                            selectedSlot = nil
                        }
                    } else if let index = selectedSlot, index / 16 == model.presetBank, index != copiedFrom {
                        requestPresetPaste(at: index)
                    } else {
                        choosingPasteTarget = true
                    }
                }.buttonStyle(BronzeDeckButtonStyle(palette: copiedPreset == nil ? .red : .yellow, size: compact ? 9 : 12))
                    .disabled(model.isApplyingSnapshot || showingKeyboard)
                    .contextMenu { Button("Cancelar cópia") { cancelPresetCopy() } }
                ForEach(0..<BronzePlayerLayout.bankCount, id: \.self) { bank in
                    Button(model.presetBankName(bank)) { model.selectPresetBank(bank) }
                        .buttonStyle(BronzeDeckButtonStyle(palette: model.presetBank == bank ? [.blue, .purple, .green, .bronze, .pink, .cyan][bank] : .presetGrey, selected: model.presetBank == bank, size: compact ? 11 : 15,
                            textColor: model.presetBank == bank ? nil : Color(bronzeHex: [0x27b9ff, 0xbd63ff, 0x35d273, 0xe8ad70, 0xff5f9e, 0x19c9d8][bank]),
                            subtleTint: model.presetBank == bank ? nil : Color(bronzeHex: [0x27b9ff, 0xbd63ff, 0x35d273, 0xe8ad70, 0xff5f9e, 0x19c9d8][bank])))
                        .bronzeTapHold(tap: { model.selectPresetBank(bank) }, hold: { bankToRename = bank; bankName = model.presetBankName(bank); bankAdvanced = false; renameBank = true })
                        .accessibilityIdentifier("bronze.bank.\(bank)").accessibilityValue(model.presetBank == bank ? "Selecionado" : "")
                }
                Button(showingKeyboard ? "Presets" : "Keyboard") { keyboardTap() }
                    .buttonStyle(BronzeDeckButtonStyle(palette: splitPads ? .green : .grey, selected: showingKeyboard || splitPads, size: compact ? 9 : 12))
                    .modifier(BronzeKeyboardHold(enabled: padsSidebarAvailable, tap: keyboardTap, hold: togglePadsSidebar))
                    .accessibilityIdentifier("bronze.keyboardToggle")
                    .accessibilityAction(named: splitPads ? "Fechar Pads e Efeitos ao lado" : "Abrir Pads e Efeitos ao lado") { togglePadsSidebar() }
            }.frame(height: compact ? 26 : 35)
            if showingKeyboard {
                performanceKeyboard
            } else {
                presetGrid(compact: compact)
            }
        }.padding(.horizontal, compact ? 5 : 8).padding(.vertical, phone ? 2 : (compact ? 5 : 8)).modifier(BronzeDeckSurface())
    }

    private var performanceKeyboard: some View {
                HStack(spacing: 5) {
                    BronzeLiveContent(source: model.livePitch) { pitch in
                        BronzeKeyboardExpressionWheel(title: "Pitch", mark: "H", value: Binding(get: { pitch }, set: { model.setKeyboardPitch($0) }), spring: true)
                    }
                    BronzeLiveContent(source: model.liveModulation) { modulation in
                        BronzeKeyboardExpressionWheel(title: "Mod", mark: "K", value: Binding(get: { modulation }, set: { model.setKeyboardModulation($0) }), spring: false)
                    }
                    BronzeLiveContent(source: model.midiKeyboardNotes) { notes in
                        BronzePerformanceKeyboard(midiNotes: notes) { note, pressed, velocity in model.setKeyboardNote(note, pressed: pressed, velocity: velocity) }
                    }
                }
    }

    private func presetGrid(compact: Bool) -> some View {
                VStack(spacing: BronzePlayerLayout.compactPhone(compact) ? 3 : 5) {
                    if choosingPasteTarget { Text("Toque no preset de destino").font(.bronzeUI(12)).foregroundStyle(.white) }
                    ForEach(0..<2, id: \.self) { row in
                        HStack(spacing: BronzePlayerLayout.compactPhone(compact) ? 3 : 5) {
                            ForEach(0..<BronzePlayerLayout.columns, id: \.self) { column in
                                preset(model.presetBank * 16 + row * BronzePlayerLayout.columns + column, compact: compact)
                            }
                        }
                    }
                }
    }

    private func preset(_ index: Int, compact: Bool) -> some View {
        let slot = model.presets[index]
        let presetColor = BronzePresetPalette.colors[slot.modules == nil && slot.name == "Empty" ? BronzePresetPalette.order[index % 16] : slot.color]
        let color = model.activePreset == index
            ? presetColor
            : presetColor.opacity(0.20)
        return HStack(spacing: 8) {
            Text(String(format: "%02d", index % 16 + 1)).font(.bronzeUI(compact ? 9 : 12))
            Text(slot.modules == nil && slot.name == "Empty" ? "Preset" : slot.name).font(.bronzeUI(compact ? 10 : 13)).lineLimit(1).minimumScaleFactor(0.6)
                .foregroundStyle(model.activePreset == index ? Color.black : presetColor)
        }.foregroundStyle(model.activePreset == index ? Color.black : Color.white).padding(.horizontal, 10).frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(LinearGradient(colors: [color, model.activePreset == index ? color.opacity(0.68) : presetColor.opacity(0.08)], startPoint: .topLeading, endPoint: .bottomTrailing).background(Color(bronzeHex: 0x202020)))
            .clipShape(BronzeTheme.buttonShape)
            .overlay { if (copiedPreset == nil ? model.activePreset : selectedSlot) == index { BronzePresetHighlight() } }
            .bronzeTapHold(tap: { selectSlot(index) },
                           hold: { selectedSlot = index; openPreset(index) })
            .accessibilityAddTraits(.isButton).accessibilityLabel("Preset \(index % 16 + 1): \(slot.name)")
            .accessibilityIdentifier("bronze.preset.\(index)")
            .accessibilityAction { selectSlot(index) }
            .accessibilityAction(named: "Editar preset") { openPreset(index) }
    }

    private func selectSlot(_ index: Int) {
        selectedSlot = index
        if copiedPreset == nil { model.recallPreset(index) }
        else if choosingPasteTarget, index != copiedFrom { requestPresetPaste(at: index) }
    }

    private func requestPresetPaste(at index: Int) {
        choosingPasteTarget = false
        pasteTarget = index
        if model.presets[index].modules == nil { paste() } else { confirmPaste = true }
    }

    private func cancelPresetCopy() {
        choosingPasteTarget = false
        pasteTarget = nil; copiedPreset = nil; copiedFrom = nil; selectedSlot = nil
    }

    private func paste() {
        guard let index = pasteTarget, let copiedPreset else { return }
        model.pastePreset(copiedPreset, at: index) { cancelPresetCopy() }
    }

}

/// Keyboard: toque normal alterna Presets/Keyboard; segurar (clique direito no
/// Mac) abre e fecha a lateral de Pads + FX só no iPad e no Mac. No iPhone continua o botão simples.
private struct BronzeKeyboardHold: ViewModifier {
    let enabled: Bool
    let tap: () -> Void
    let hold: () -> Void
    @ViewBuilder func body(content: Content) -> some View {
        if enabled { content.bronzeTapHold(tap: tap, hold: hold) } else { content }
    }
}

struct BronzeDial: View {
    @Environment(\.bronzeLearnAction) private var learn
    @Binding var value: Double
    var tint = Color.bronzeLight
    var label: String
    var displayValue: String? = nil
    var definition: BronzeProcessorParameter? = nil
    var step = 0.01
    var toggle: BronzeKnobToggle? = nil
    @State private var focused = false
    private var dialButton: some View {
        Button { focused = true } label: {
            BronzeDialFace(value: value, tint: tint).contentShape(Rectangle())
        }.buttonStyle(.plain)
    }
    var body: some View {
        Group {
            if let learn { dialButton.bronzeTapHold(tap: { focused = true }, hold: learn) }
            else { dialButton }
        }
            .background(BronzeKnobFocusPresenter(isPresented: $focused, value: $value, label: label,
                displayValue: displayValue, definition: definition, step: step, tint: tint, toggle: toggle))
            .accessibilityLabel(label).accessibilityValue(displayValue ?? definition.map { $0.text($0.value(value)) } ?? "\(Int(value * 100))%")
            .accessibilityHint("Toque para ajustar com o slider e os botões mais e menos")
            .onDisappear { focused = false }
    }
}

struct BronzeDialFace: View {
    let value: Double
    let tint: Color
    var body: some View {
        GeometryReader { geometry in
            let side = min(geometry.size.width, geometry.size.height)
            ZStack {
                Circle().fill(Color(bronzeHex: 0x282a2f))
                Circle().trim(from: 0, to: min(1, max(0, value)) * 0.75).stroke(tint.opacity(0.9), lineWidth: side * 0.18)
                    .padding(side * 0.1).rotationEffect(.degrees(135))
                    .shadow(color: tint.opacity(0.55), radius: 3)
                Circle().fill(RadialGradient(colors: [Color(bronzeHex: 0x34373c), Color(bronzeHex: 0x020304), .black], center: .topLeading, startRadius: 0, endRadius: side * 0.6))
                    .overlay(Circle().stroke(.white.opacity(0.16), lineWidth: 1))
                    .overlay(Circle().stroke(.black, lineWidth: 2).padding(-2))
                    .padding(side * 0.2)
                Capsule().fill(tint.opacity(0.85)).frame(width: max(1, side * 0.035), height: side * 0.3)
                    .offset(y: -side * 0.18).rotationEffect(.degrees(-135 + min(1, max(0, value)) * 270))
            }.padding(3)
        }
    }
}

struct BronzeLiveContent<Value: Equatable, Content: View>: View {
    @ObservedObject var source: BronzeLiveValue<Value>
    @ViewBuilder var content: (Value) -> Content
    var body: some View { content(source.value) }
}

struct BronzeMiniMeter: View {
    let level: Double
    var rightLevel: Double? = nil
    var roundedEnds = false

    var body: some View {
        GeometryReader { proxy in
            let laneWidth = max(0, (proxy.size.width - 1) / 2)
            let outline = RoundedRectangle(cornerRadius: roundedEnds ? laneWidth / 2 : 0, style: .circular)
            HStack(spacing: 1) {
                lane(level, height: proxy.size.height, outline: outline)
                lane(rightLevel ?? level, height: proxy.size.height, outline: outline)
            }
        }.accessibilityHidden(true)
    }

    private func lane(_ peak: Double, height: CGFloat, outline: RoundedRectangle) -> some View {
        let orange = Color(bronzeHex: 0xff981a)
        return LinearGradient(stops: [
            .init(color: Color(bronzeHex: 0x00e568), location: 0),
            .init(color: Color(bronzeHex: 0x79f52a), location: 0.767),
            .init(color: Color(bronzeHex: 0xffe633), location: 0.767),
            .init(color: Color(bronzeHex: 0xffe633), location: 0.883),
            .init(color: orange, location: 0.883),
            .init(color: roundedEnds && peak > 1 ? Color(bronzeHex: 0xff3e32) : orange, location: 1)
        ], startPoint: .bottom, endPoint: .top)
        .mask(alignment: .bottom) { outline.frame(height: height * BronzeMeterDisplay.position(peak: peak)) }
        .background(Color.black, in: outline)
        .overlay(outline.strokeBorder(.black.opacity(0.7), lineWidth: 0.5))
        .animation(.linear(duration: 0.09), value: peak)
    }
}

struct BronzeModuleFader: View {
    @Binding var value: Double
    @ObservedObject private var appearance = BronzeAppearance.shared
    let level: BronzeLiveValue<SIMD2<Double>>
    let label: String
    /// Bronze Drummer: um toque não pula o fader; ele só anda arrastando, a partir de onde está.
    var dragOnly = false
    @State private var dragStart: Double?
    private var displayValue: String {
        guard value > 0 else { return "−∞ dB" }
        let db = BronzeModuleGain.decibels(value)
        return String(format: db >= 0.05 ? "+%.1f dB" : "%.1f dB", abs(db) < 0.05 ? 0 : db)
    }
    var body: some View {
        VStack(spacing: 4) {
            Text("VOLUME").font(.bronzeUI(8)).foregroundStyle(.secondary)
            GeometryReader { proxy in
                let width = max(1, min(BronzePlayerLayout.mobile ? 54 : 38, proxy.size.width - 2))
                let laneWidth = width * 0.58
                let handleWidth = min(20, laneWidth)
                let meterWidth = min(13.75, width * 0.375)
                let meterGap = min(width * 0.11, max(0, width - laneWidth - meterWidth))
                let handleHeight = min(40, proxy.size.height * 0.42)
                let travel = max(1, proxy.size.height - handleHeight)
                Group {
                    HStack(spacing: meterGap) {
                        ZStack(alignment: .top) {
                            Rectangle().fill(Color(bronzeHex: 0x121314)).frame(width: min(12, width * 0.22))
                                .overlay(Rectangle().fill(.orange.opacity(0.45)).frame(width: 1))
                            RoundedRectangle(cornerRadius: 5)
                                // Cor escolhida em Config › Fader (padrão cinza claro).
                                .fill(LinearGradient(colors: [BronzeAppearance.shade(appearance.fader, 0.3), Color(bronzeHex: appearance.fader),
                                                              BronzeAppearance.shade(appearance.fader, -0.1)], startPoint: .top, endPoint: .bottom))
                                .overlay(RoundedRectangle(cornerRadius: 5).strokeBorder(BronzeAppearance.shade(appearance.fader, -0.45), lineWidth: 0.8))
                                .overlay(Capsule().fill(Color(bronzeHex: 0xff6a00)).frame(width: min(12, max(0, handleWidth - 4)), height: 3))
                                .frame(width: handleWidth, height: handleHeight)
                                .offset(y: (1 - value / BronzeModuleGain.maximumValue) * travel)
                        }.frame(width: laneWidth).frame(maxHeight: .infinity)
                        BronzeLiveContent(source: level) {
                            BronzeMiniMeter(level: $0.x, rightLevel: $0.y, roundedEnds: true)
                        }.frame(width: meterWidth)
                    }
                }.frame(width: width).frame(maxWidth: .infinity).contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: dragOnly ? 6 : 0).onChanged { gesture in
                        if dragOnly {
                            let start = dragStart ?? value
                            if dragStart == nil { dragStart = start }
                            let moved = -gesture.translation.height / travel * BronzeModuleGain.maximumValue
                            value = min(BronzeModuleGain.maximumValue, max(0, start + moved))
                        } else {
                            let position = min(1, max(0, 1 - (gesture.location.y - handleHeight / 2) / travel))
                            value = position * BronzeModuleGain.maximumValue
                        }
                    }.onEnded { _ in dragStart = nil })
            }
            Text(displayValue)
                .font(.bronzeUI(8)).foregroundStyle(Color(bronzeHex: 0xd7dce5))
                .padding(.horizontal, 5).padding(.vertical, 3).background(.black).clipShape(RoundedRectangle(cornerRadius: 4))
                .overlay(RoundedRectangle(cornerRadius: 4).stroke(.gray.opacity(0.4)))
        }.accessibilityElement().accessibilityLabel(label).accessibilityValue(value <= 0 ? "Silêncio" : displayValue)
            .accessibilityAdjustableAction { direction in value = min(BronzeModuleGain.maximumValue, max(0, value + (direction == .increment ? 0.025 : -0.025))) }
    }
}

struct BronzeNativeModal<Content: View>: View {
    let title: String
    var canDismiss = true
    var scrollable = true
    /// Tela própria: fundo todo preto, sem a interface do app aparecendo por trás.
    var solidBlack = false
    @ViewBuilder let content: () -> Content
    @Environment(\.dismiss) private var dismiss
    var body: some View {
        VStack(spacing: 6) {
            HStack {
                Text(title).font(.bronzeUI(20)).foregroundStyle(Color.bronzeLight)
                Spacer()
                Button("Voltar") { dismiss() }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 90, height: 36).disabled(!canDismiss)
            }
            GeometryReader { geometry in
                Group {
                    if scrollable {
                        ScrollView { content().frame(maxWidth: .infinity).padding(.bottom, 12) }
                    } else { content().frame(width: geometry.size.width, height: geometry.size.height) }
                }.environment(\.bronzeContentSize, geometry.size)
            }
        }.padding(12)
            .font(.bronzeUI(12)).background { if solidBlack { Color.black.ignoresSafeArea() } else { BronzeScreenBackground() } }.preferredColorScheme(.dark)
            .interactiveDismissDisabled(!canDismiss)
    }
}

struct BronzeNativeFieldStyle: TextFieldStyle {
    func _body(configuration: TextField<Self._Label>) -> some View {
        configuration.font(.bronzeUI(14)).padding(12).background(Color.black.opacity(0.5))
            .clipShape(RoundedRectangle(cornerRadius: 6))
            .overlay(RoundedRectangle(cornerRadius: 6).stroke(Color.purple.opacity(0.35)))
    }
}


/// O REC só aparece com a biblioteca desbloqueada (some ao bloquear, volta ao desbloquear).
private struct BronzeRecSlot: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let size: CGFloat
    let width: CGFloat
    var body: some View {
        if model.recordingAvailable || model.recording {
            BronzeRecButton(model: model, size: size).frame(width: width)
        }
    }
}

/// REC: vermelho; armar pede confirmação, parar não. Gravando, pulsa rápido.
private struct BronzeRecButton: View {
    @ObservedObject var model: BronzeNativeAppModel
    let size: CGFloat
    @State private var confirm = false
    private var canTap: Bool { model.recording || (model.recordingToName == nil && model.persistenceAvailable) }
    private func tap() {
        guard canTap else { return }
        if model.recording { model.stopRecording() } else { confirm = true }
    }
    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30.0, paused: !model.recording)) { context in
            let phase = context.date.timeIntervalSinceReferenceDate * 2 * Double.pi / 0.7
            Button("REC") { tap() }
                .buttonStyle(BronzeDeckButtonStyle(palette: .red, selected: model.recording, size: size))
                .opacity(model.recording ? 0.6 + 0.4 * cos(phase) : 1)
                .disabled(!canTap)
        }
        // Clique direito (Mac) ou toque longo (iPad) abre o Learn do REC.
        .modifier(BronzeLearnOnHold(model: model, target: "rec", tapAction: { tap() }))
        .accessibilityIdentifier("bronze.transport.rec")
        .accessibilityValue(model.recording ? "Gravando" : "Parado")
        .alert("Armar gravação?", isPresented: $confirm) {
            Button("Cancelar", role: .cancel) {}
            Button("Gravar") { model.startRecording() }
        } message: {
            let names = BronzeRecordingSupport.sources.filter { model.recordSources & $0.bit != 0 }.map(\.name)
            Text("Entra na gravação: \(names.joined(separator: ", ")). Para mudar, abra Config Rec nas configurações.")
        }
    }
}

/// Depois de parar: o nome já vem preenchido (Rec - 001, 002…) e pode ser trocado.
private struct BronzeRecordingNameDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    let pending: BronzeNativeAppModel.PendingRecording
    @State var name: String
    var body: some View {
        BronzeEditDialog(title: "Salvar gravação", height: 260) {
            VStack(spacing: 10) {
                TextField("Nome da gravação", text: $name).textFieldStyle(BronzeNativeFieldStyle()).font(.bronzeUI(18))
                Text("Fica na playlist \(BronzeUserWorkspace.myRecordName).").font(.bronzeUI(11)).foregroundStyle(.secondary)
            }.padding(.top, 8)
        } actions: {
            Button("Salvar") { model.saveRecording(pending, name: name) }
                .buttonStyle(BronzeDeckButtonStyle(palette: .green))
                .disabled(name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
        }
    }
}

private struct BronzeNativeTrackPosition: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject private var clock: BronzeLiveValue<Double>
    init(model: BronzeNativeAppModel) {
        self.model = model
        self.clock = model.trackClock
    }
    @Environment(\.dismiss) private var dismiss
    var body: some View {
        BronzeEditDialog(title: "Posição da música", height: 320) {
            VStack(spacing: 12) {
                Text(model.selectedLoop?.name ?? "Selecione uma música na playlist").font(.bronzeUI(16)).lineLimit(1)
                GeometryReader { g in
                    ZStack(alignment: .leading) {
                        Color(white: 0.1)
                        Path { path in
                            for tick in 0...20 {
                                let x = g.size.width * Double(tick) / 20
                                path.move(to: CGPoint(x: x, y: tick % 5 == 0 ? 15 : 35))
                                path.addLine(to: CGPoint(x: x, y: g.size.height - 15))
                            }
                        }.stroke(Color.white.opacity(0.25), lineWidth: 1)
                        let x = g.size.width * min(1, clock.value / max(1, model.loopDuration))
                        Rectangle().fill(Color.bronzeLight).frame(width: 2).offset(x: x)
                        Image(systemName: "arrowtriangle.down.fill").foregroundStyle(Color.bronzeLight)
                            .frame(width: 14).offset(x: min(g.size.width - 14, max(0, x - 7)), y: -g.size.height / 2 + 10)
                    }.contentShape(Rectangle())
                        .gesture(DragGesture(minimumDistance: 0).onChanged { value in
                            model.seekLoop(to: min(1, max(0, value.location.x / max(1, g.size.width))) * model.loopDuration)
                        })
                }.frame(height: 100).clipShape(RoundedRectangle(cornerRadius: 6))
                Text(String(format: "%.1f / %.1f s", clock.value, model.loopDuration)).font(.bronzeUI(12))
                if model.loopPlaying { Text("Pare a música para mover a agulha.").font(.bronzeUI(11)).foregroundStyle(.secondary) }
            }
        } actions: {
            Button("Fechar") { dismiss() }.buttonStyle(BronzeDeckButtonStyle(palette: .grey))
        }
    }
}

private struct BronzeMetronomeDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    @State private var learn = false
    @State private var clear = false
    private static let integerFormat: NumberFormatter = {
        let format = NumberFormatter()
        format.numberStyle = .none
        return format
    }()
    private var mappingLabel: String {
        guard let mapping = model.midiSettings.controls["click"] else { return "Não mapeado" }
        return "\(mapping.label) · CH \(mapping.channel)"
    }
    var body: some View {
        BronzeEditDialog(title: "Metrônomo", height: 330) {
            VStack(spacing: 12) {
                HStack(spacing: 10) {
                    Button("A-B") {
                        model.setMetronomeOptions(accent: !model.metronomeAccent, doubleTime: model.metronomeDoubleTime)
                    }.buttonStyle(BronzeDeckButtonStyle(palette: model.metronomeAccent ? .bronze : .grey, selected: model.metronomeAccent, size: 15))
                    HStack(spacing: 6) {
                        signatureField(numerator: true)
                        Text("/").font(.bronzeUI(24)).foregroundStyle(Color.bronzeLight)
                        signatureField(numerator: false)
                    }.frame(maxWidth: .infinity)
                    Button("2x") {
                        model.setMetronomeOptions(accent: model.metronomeAccent, doubleTime: !model.metronomeDoubleTime)
                    }.buttonStyle(BronzeDeckButtonStyle(palette: model.metronomeDoubleTime ? .bronze : .grey, selected: model.metronomeDoubleTime, size: 15))
                }.frame(height: 54).padding(10).modifier(BronzeDeckSurface(radius: 10))
                    .environment(\.bronzeConfigurationBorders, true)
                HStack(spacing: 4) {
                    ForEach(1...5, id: \.self) { sound in
                        Button("Click \(sound)") { model.selectMetronomeClick(sound) }
                            .buttonStyle(BronzeDeckButtonStyle(palette: model.metronomeClickSound == sound ? .bronze : .grey, selected: model.metronomeClickSound == sound))
                    }
                }.frame(height: 42)
                HStack(spacing: 8) {
                    Button { learn = true } label: {
                        VStack(spacing: 4) {
                            Text("Learn CC · ON / OFF")
                            Text(mappingLabel).font(.bronzeUI(10))
                        }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .grey))
                    Button("Clean") { clear = true }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 76)
                }.frame(height: 46)
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
        }
        .fullScreenCover(isPresented: $learn) { Group { BronzeMIDILearnDialog(model: model, target: "click") }.bronzePhoneMargins() }
        .alert("Limpar mapeamento?", isPresented: $clear) {
            Button("Cancelar", role: .cancel) { }
            Button("Limpar", role: .destructive) { model.clearMIDIMapping("click") }
        }
    }
    private func signatureField(numerator: Bool) -> some View {
        TextField(numerator ? "Numerador" : "Denominador", value: Binding(
            get: { numerator ? model.timeSignatureNumerator : model.timeSignatureDenominator },
            set: { value in model.setTimeSignature(
                numerator: numerator ? value : model.timeSignatureNumerator,
                denominator: numerator ? model.timeSignatureDenominator : value) }
        ), formatter: Self.integerFormat)
            .keyboardType(.numberPad).multilineTextAlignment(.center)
            .font(.bronzeUI(24)).foregroundStyle(Color.bronzeLight)
            .frame(minWidth: 38, maxWidth: .infinity, minHeight: 44)
            .background(Color.black.opacity(0.4)).cornerRadius(6)
            .accessibilityLabel(numerator ? "Numerador do compasso" : "Denominador do compasso")
    }
}
