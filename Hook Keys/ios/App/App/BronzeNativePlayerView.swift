import Combine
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
    /// As medidas da tela do Mac (no iPhone a janela inteira é reduzida para caber, veja `BronzeScaledWindow`).
    static let desktopLook = runsOnMac || scaledDesktop
    @MainActor static var runsOnIPad: Bool { !runsOnMac && UIDevice.current.userInterfaceIdiom == .pad }
    /// Celular (iPhone) com a tela baixa: os espaços entre os controles diminuem.
    @MainActor static func compactPhone(_ compact: Bool) -> Bool { compact && !desktopLook && !runsOnIPad }

    static func performanceButtonFontSize(_ size: CGFloat) -> CGFloat {
        desktopLook ? size + 6 : size
    }

    /// Painel de baixo do player (presets ou teclado).
    static func presetPanelHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if desktopLook { return min(210, max(96, height * 0.23)) }
        return compact ? 106 : min(172, height * 0.21)
    }

    /// Altura do teclado do player: o painel menos a fileira dos bancos, o espaço entre eles e as margens.
    @MainActor static func keyboardHeight(compact: Bool, height: CGFloat) -> CGFloat {
        let phone = compactPhone(compact)
        let bankRow: CGFloat = compact ? 26 : 35
        let spacing: CGFloat = phone ? 3 : (compact ? 4 : 7)
        let padding: CGFloat = phone ? 2 : (compact ? 5 : 8)
        return presetPanelHeight(compact: compact, height: height) - bankRow - spacing - padding * 2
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

/// Cores dos botões dos módulos no visual estúdio.
enum BronzeModuleLook {
    static let on = Color(bronzeHex: 0x3ee07a)        // ON, HLD e MOD ligados
    static let off = Color(bronzeHex: 0xff5a5a)       // LED de desligado (OFF, HLD, MOD/BEND)
    static let octave = Color(bronzeHex: 0xffb02e)    // OCT deslocada
    static let transpose = Color(bronzeHex: 0xb18cff) // página TRS
    static let bend = Color(bronzeHex: 0x5ec8ff)      // página BEND
    static let learn = Color(bronzeHex: 0xffd60a)     // faixa esperando a nota
    static let settings = Color(bronzeHex: 0xffa040)  // o mesmo laranja da engrenagem do topo
    /// Organ, Synth e módulo vazio: o verde de antes.
    static let noSound: UInt32 = 0x3ee07a
}

/// Botões pequenos dos módulos (faixa, OCT/TRS, HLD, MOD/BEND, ON/OFF) no visual estúdio: vidro escuro
/// que acende na própria cor quando ligado. Só o ON/OFF tem o LED na lateral (`led`), que fica na cor
/// de "desligado" (`offTint`, vermelho) quando o módulo está OFF.
struct BronzeModuleKeyStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled
    @Environment(\.bronzeButtonRadius) private var cornerRadius
    var tint: Color
    var active = false
    var offTint: Color? = nil
    var filled = false
    var led = false
    var size: CGFloat = 9
    func makeBody(configuration: Configuration) -> some View {
        let shape = RoundedRectangle(cornerRadius: max(5, cornerRadius), style: .continuous)
        let ledColor = active ? (filled ? Color.white.opacity(0.9) : tint) : (offTint ?? Color.white.opacity(0.16))
        return configuration.label
            .font(.bronzeUI(size)).lineLimit(1).minimumScaleFactor(0.6)
            .foregroundStyle(active ? (filled ? Color.black.opacity(0.85) : Color.white) : Color.white.opacity(0.72))
            .padding(.leading, led ? 7 : 3).padding(.trailing, 3)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background {
                ZStack(alignment: .leading) {
                    Color(bronzeHex: 0x0f1218)
                    if active {
                        LinearGradient(colors: filled ? [tint, tint.opacity(0.72)] : [tint.opacity(0.42), tint.opacity(0.1)], startPoint: .top, endPoint: .bottom)
                    } else {
                        LinearGradient(colors: [Color.white.opacity(0.08), Color.white.opacity(0.02)], startPoint: .top, endPoint: .bottom)
                    }
                    if led {
                        Capsule().fill(ledColor).frame(width: 2.5).padding(.vertical, 5).padding(.leading, 3)
                            .shadow(color: active || offTint != nil ? ledColor : .clear, radius: 3)
                    }
                }
            }
            .clipShape(shape)
            .overlay(shape.stroke(active ? tint.opacity(0.85) : Color.white.opacity(0.1), lineWidth: 1).allowsHitTesting(false))
            .shadow(color: active ? tint.opacity(0.4) : .clear, radius: 5)
            .contentShape(shape)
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
        // Mesmo fundo dos painéis do player, com o brilho e a borda fina do visual de estúdio.
        if BronzePlayerLayout.desktopLook {
            content
                .environment(\.bronzeButtonRadius, 12)
                .padding(.horizontal, 10)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(BronzeTheme.playerPanel))
                .background(Self.sheen(radius: 16))
                .padding(.horizontal, 6)
                .frame(maxWidth: .infinity)
        } else {
            content
                .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(BronzeTheme.playerPanel))
                .background(Self.sheen(radius: 10))
        }
    }

    private static func sheen(radius: CGFloat) -> some View {
        RoundedRectangle(cornerRadius: radius, style: .continuous)
            .stroke(Color.white.opacity(0.07), lineWidth: 1)
            .shadow(color: .black.opacity(0.45), radius: 6, y: 2)
            .allowsHitTesting(false)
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
    let model: BronzeNativeAppModel
    /// As mudanças do model chegam por aqui; com um modal de tela cheia por cima, ficam seguradas.
    @ObservedObject var gate: BronzeCoverGate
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
    @State private var showPitchMenu = false
    @State private var showMetronomeWarning = false
    @State private var showTempo = false
    @State private var learnTapTempo = false
    @State private var clearTapTempo = false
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
    // Módulos com o MOD virado para BEND (segurar o MOD vira a página e segurar de novo volta).
    @State private var bendPages: Set<Int> = []
    // Com a playlist lateral aberta, Mac e iPad escondem os botões internos
    // dos módulos (faixa, Oct/Trs, HLD/MOD) e compactam o cabeçalho.
    private var compressForPlaylist: Bool { splitPlaylist || splitPads }
    private var sidebarOpen: Bool { splitPlaylist || splitPads }
    private var padsSidebarAvailable: Bool { BronzePlayerLayout.desktopLook || BronzePlayerLayout.runsOnIPad }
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
            // Um caminho só, para o player não ser recriado quando o iPhone gira.
            let margins = phoneLandscapeMargins(for: safeArea)
            deck(transportInsets: transportPadding)
                .padding(.leading, margins?.leading ?? 0)
                .padding(.trailing, margins?.trailing ?? 0)
                // No iPhone, um teclado já fechado não pode devolver a margem de baixo.
                .ignoresSafeArea(BronzePlayerLayout.scaledDesktop ? .all : .container, edges: margins == nil ? .bottom : [.horizontal, .bottom])
        }
        // Janela reduzida: a margem da câmera fica maior que a área segura e precisa da cor do fundo também.
        .background { if BronzePlayerLayout.scaledDesktop { BronzeAppearanceBackground().ignoresSafeArea() } }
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
        .sheet(isPresented: $renameBank) { bankEditor.bronzePhoneKeyboard() }
        .onChange(of: model.presetBank) { _ in selectedSlot = nil; pasteTarget = nil }
        .fullScreenCover(item: Binding(get: { model.recordingToName }, set: { model.recordingToName = $0 })) { pending in
            BronzeRecordingNameDialog(model: model, pending: pending, name: model.nextRecordingName).bronzePhoneKeyboard()
        }
        .sheet(isPresented: $showTempo) {
            BronzeNativeModal(title: "BPM") {
                VStack(spacing: 12) {
                    TextField("BPM", text: $tempoText).keyboardType(.numberPad).textFieldStyle(BronzeNativeFieldStyle())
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
            .bronzePhoneKeyboard()
        }
        .alert("Substituir este preset?", isPresented: $confirmPaste) {
            Button("Cancelar", role: .cancel) { pasteTarget = nil }
            Button("Colar", role: .destructive) { paste() }
        } message: { Text("O preset copiado será salvo na posição selecionada.") }
    }

    private var editedTempo: Double? {
        guard let value = Double(tempoText.trimmingCharacters(in: .whitespacesAndNewlines)
            .replacingOccurrences(of: ",", with: "."))?.rounded(), (60...300).contains(value) else { return nil }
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
                        .frame(width: geometry.size.width * 0.30).modifier(BronzeStudioPanel(radius: 12))
                } else if splitPads {
                    BronzePadsFXSidebar(model: model)
                        .frame(width: geometry.size.width * 0.30).modifier(BronzeStudioPanel(radius: 12))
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
            .overlayPreferenceValue(BronzePitchMenuAnchor.self) { pitchMenu(anchor: $0) }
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
        BronzePlayerLayout.presetPanelHeight(compact: compact, height: height)
    }

    private func transportHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if BronzePlayerLayout.desktopLook { return min(68, max(56, height * 0.08)) }
        return compact ? 32 : 47
    }

    private func mixerHeaderHeight(compact: Bool, height: CGFloat) -> CGFloat {
        if BronzePlayerLayout.scaledDesktop { return 86 }
        if BronzePlayerLayout.desktopLook { return min(84, max(68, height * 0.095)) }
        return compact ? 44 : 62
    }

    private func transportControlFont(compact: Bool) -> CGFloat {
        if BronzePlayerLayout.desktopLook { return compact ? 14 : 17 }
        return compact ? 7 : 9
    }

    private func transportButtonWidth(compact: Bool, width: CGFloat) -> CGFloat {
        if BronzePlayerLayout.desktopLook { return min(88, max(48, width * 0.054)) }
        return compact ? 35 : 48
    }

    private func transport(compact: Bool, width: CGFloat) -> some View {
        let onMac = BronzePlayerLayout.desktopLook
        let onIPad = BronzePlayerLayout.runsOnIPad
        let buttonWidth = transportButtonWidth(compact: compact, width: width)
        let logoWidth: CGFloat = onMac ? 40 : (compact ? 23 : 32)
        let brandWidth: CGFloat = onMac ? min(172, max(144, width * 0.135)) : (compact ? 138 : (onIPad ? 154 : 176))
        return HStack(spacing: onMac ? 8 : 2) {
            HStack(spacing: 4) {
                if showChords {
                    // A própria área da logo vira o display dos acordes do MIDI 1.
                    BronzeChordLabel(chord: model.chordDisplay, size: onMac ? 24 : (compact ? 16 : 22))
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
                    if !onMac && !onIPad {
                        // Celular: um botão só, OCT/TRS, abre o menu flutuante do Oct e do Trs global;
                        // o transporte ganha a largura dos quatro botões (e o CAM cabe).
                        pitchMenuButton(compact: compact).frame(width: compact ? 70 : 84)
                    } else {
                        pitchControls(compact: compact, buttonWidth: buttonWidth)
                    }
                    Button("PANIC") { model.panic() }
                        .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xff4d5e), size: transportControlFont(compact: compact),
                                                            radius: onMac ? 12 : 8, idleTint: true))
                        .frame(width: buttonWidth)
                // No celular os botões usam quase toda a altura do transporte.
                }.padding(onMac ? 0 : (BronzePlayerLayout.compactPhone(compact) ? 1 : 5))
            }
            HStack(spacing: onMac ? 6 : 2) {
                #if targetEnvironment(macCatalyst)
                transportUsage("CPU", percent: 100, compact: compact).bronzeLiveSlot {
                    BronzeLiveContent(source: model.cpuLive) { transportUsage("CPU", percent: $0, compact: compact) }
                }
                #endif
                transportUsage("RAM", percent: 100, compact: compact).bronzeLiveSlot {
                    BronzeLiveContent(source: model.memoryLive) { transportUsage("RAM", percent: $0, compact: compact) }
                }
            }.padding(onMac ? 0 : 3)
        }
        .frame(height: onMac ? BronzeHeaderPanel.controlHeight : nil)
        .modifier(BronzeHeaderPanel())
    }

    @ViewBuilder private func transportMedia(compact: Bool) -> some View {
        let onMac = BronzePlayerLayout.desktopLook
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
                    Text(model.catalogDownloadInstalling ? "Salvando…" : "100%").fixedSize().bronzeLiveSlot(alignment: .trailing) {
                        BronzeLiveContent(source: model.catalogDownloadPercent) { percent in
                            Text(model.catalogDownloadInstalling ? "Salvando…" : percent.map { "\($0)%" } ?? "…")
                        }.fixedSize()
                    }
                }.font(.bronzeUI(compact ? 8 : 10))
                ProgressView(value: 1.0).progressViewStyle(.linear).bronzeLiveSlot {
                    BronzeLiveContent(source: model.catalogDownloadPercent) { percent in
                        ProgressView(value: percent.map { Double($0) / 100 }).progressViewStyle(.linear).tint(.green)
                    }
                }
            }.padding(.horizontal, 7).frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(Color(bronzeHex: 0x153323)).clipShape(shape)
                .accessibilityElement(children: .combine).accessibilityIdentifier("bronze.transport.download")
        } else {
            HStack(spacing: onMac ? 8 : 4) {
                // Clique direito (Mac) ou toque longo (iPad) abre o Learn do Play / Stop, mesmo sem música.
                Button { model.toggleLoopPlayback() } label: { Image(systemName: model.loopPlaying ? "stop.fill" : "play.fill") }
                    .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: model.loopPlaying ? 0xff4d5e : 0x3ee07a), active: true,
                                                        size: onMac ? 17 : (compact ? 10 : 14), radius: onMac ? 10 : 7))
                    .accessibilityLabel(model.loopPlaying ? "Stop" : "Play")
                    .disabled(model.selectedLoop == nil || model.loadingLoop)
                    .modifier(BronzeLearnOnHold(model: model, target: "transport", tapAction: {
                        if model.selectedLoop != nil && !model.loadingLoop { model.toggleLoopPlayback() }
                    }))
                    .frame(width: deckWidth)
                // Com música escolhida, a barra com a bolinha fica embaixo do nome (como a do Spotify).
                VStack(spacing: 0) {
                    HStack(spacing: 4) {
                        if let name = model.selectedLoop?.name {
                            Text(name).font(.bronzeUI(musicFont)).lineLimit(1).frame(maxWidth: .infinity, alignment: onMac ? .leading : .center)
                        } else {
                            Text(onMac ? "Selecionar música" : "Nenhuma música selecionada").font(.bronzeUI(musicFont)).lineLimit(1)
                                .frame(maxWidth: .infinity, alignment: onMac ? .leading : .center)
                        }
                        Text(remainingTime(at: 0)).fixedSize().bronzeLiveSlot(alignment: .trailing) {
                            BronzeLiveContent(source: model.trackClock) { Text(remainingTime(at: $0)) }.fixedSize()
                        }
                            .font(.bronzeUI(musicFont)).monospacedDigit().foregroundStyle(Color(bronzeHex: 0xff8fd8))
                            .shadow(color: Color(bronzeHex: 0xff4fd8).opacity(0.6), radius: 3).fixedSize()
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                        .accessibilityElement(children: .combine)
                        .accessibilityLabel("Abrir playlist")
                        .accessibilityAddTraits(.isButton)
                        .accessibilityAction { openTracks() }
                    if model.selectedLoop != nil {
                        BronzeTransportSeekBar(clock: model.trackClock, duration: model.loopDuration,
                                               canSeek: !model.loopPlaying && !model.loadingLoop && model.loopDuration > 0,
                                               compact: compact || onPhone, seek: { model.seekLoop(to: $0) })
                    }
                }.frame(maxWidth: .infinity, maxHeight: .infinity).contentShape(Rectangle())
                    .onTapGesture { openTracks() }
                // REC na direita, depois do tempo da música.
                BronzeRecSlot(model: model, account: model.account, size: onMac ? 14 : (compact ? 9 : 11),
                              width: deckWidth)
            }.padding(onPhone ? 1 : 5).padding(.trailing, onMac ? 5 : 0)
                // Rec armado: o transporte sai do roxo para o vermelho.
                .background(LinearGradient(colors: model.recording
                    ? [Color(bronzeHex: 0x8a1a1a), Color(bronzeHex: 0x3a0909)]
                    : [Color(bronzeHex: 0x2c1538), Color(bronzeHex: 0x120a1a)], startPoint: .top, endPoint: .bottom))
                .animation(.easeInOut(duration: 0.2), value: model.recording)
                .clipShape(shape)
                .overlay(shape.strokeBorder(Color(bronzeHex: model.recording ? 0xff4d5e : 0xc04dff).opacity(onMac ? 0.5 : 0.65)).allowsHitTesting(false))
                .shadow(color: Color(bronzeHex: model.recording ? 0xff4d5e : 0xc04dff).opacity(0.25), radius: 6)
        }
    }

    private func transportTimeSignature(_ zoom: CGFloat) -> some View {
        HStack(spacing: 0) {
            signatureMenu("Numerador", value: model.timeSignatureNumerator, choices: 1...16, zoom: zoom) {
                model.setTimeSignature(numerator: $0, denominator: model.timeSignatureDenominator)
            }
            Text("/").font(.bronzeUI(14 * zoom)).foregroundStyle(.secondary).padding(.top, 14 * zoom)
                .accessibilityHidden(true)
            signatureMenu("Denominador", value: model.timeSignatureDenominator, choices: 1...16, zoom: zoom) {
                model.setTimeSignature(numerator: model.timeSignatureNumerator, denominator: $0)
            }
        }
        .overlay(alignment: .top) {
            Text("Compasso").font(.bronzeUI(12 * zoom)).foregroundStyle(Color.bronzeLight)
                .padding(.top, 3 * zoom).allowsHitTesting(false).accessibilityHidden(true)
        }
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous)
            .fill(LinearGradient(colors: [Color.white.opacity(0.075), Color.white.opacity(0.02)], startPoint: .top, endPoint: .bottom)))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).stroke(Color.white.opacity(0.09), lineWidth: 1).allowsHitTesting(false))
    }

    private func signatureMenu<Choices: RandomAccessCollection>(_ name: String, value: Int, choices: Choices, zoom: CGFloat,
                                                                 select: @escaping (Int) -> Void) -> some View where Choices.Element == Int {
        Menu {
            Picker(name, selection: Binding(get: { value }, set: select)) {
                ForEach(choices, id: \.self) { choice in Text(verbatim: "\(choice)").tag(choice) }
            }.pickerStyle(.inline)
        } label: {
            HStack(spacing: 4) {
                Text(verbatim: "\(value)").font(.bronzeUI(16 * zoom)).monospacedDigit()
                Image(systemName: "chevron.down").font(.system(size: 7 * zoom, weight: .bold))
            }
            .padding(.top, 14 * zoom)
            .frame(maxWidth: .infinity, maxHeight: .infinity).contentShape(Rectangle())
        }
        .menuIndicator(.hidden).buttonStyle(.plain).foregroundStyle(.white)
        .accessibilityLabel("\(name) do compasso").accessibilityValue("\(value)")
    }

    private func transportUsage(_ title: String, percent: Int?, compact: Bool) -> some View {
        let fraction = min(1, max(0, Double(percent ?? 0) / 100))
        let color = Color(bronzeHex: fraction > 0.85 ? 0xff4d5e : fraction > 0.65 ? 0xffb02e : 0x3ee07a)
        return VStack(spacing: 2) {
            Text(title).tracking(1).foregroundStyle(.white.opacity(0.55))
            Text(percent.map { "\($0)%" } ?? "--").monospacedDigit().foregroundStyle(.white)
            Capsule().fill(Color.white.opacity(0.1)).frame(height: 3)
                .overlay(alignment: .leading) {
                    GeometryReader { bar in
                        Capsule().fill(color).frame(width: bar.size.width * fraction).shadow(color: color, radius: 3)
                    }
                }
                .padding(.horizontal, 5)
        }
        .font(.bronzeUI(BronzePlayerLayout.desktopLook ? 11 : (compact ? 7 : 9)))
        .frame(width: BronzePlayerLayout.desktopLook ? 37 : (compact ? 34 : 49))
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
        }.buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: value * direction > 0, size: transportControlFont(compact: compact),
                                             radius: BronzePlayerLayout.desktopLook ? 12 : 8))
    }

    private func pitchMenuButton(compact: Bool) -> some View {
        let shifted = model.mixer.octave != 0 || model.mixer.transpose != 0
        return Button("OCT/TRS") { showPitchMenu.toggle() }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: shifted || showPitchMenu,
                                                size: transportControlFont(compact: compact), radius: 8))
            .anchorPreference(key: BronzePitchMenuAnchor.self, value: .bounds) { $0 }
            .accessibilityIdentifier("bronze.transport.pitchMenu")
            .accessibilityValue("Oct \(model.mixer.octave), Trs \(model.mixer.transpose)")
    }

    /// Menu flutuante do OCT/TRS do celular: Oct e Trs global com − e +; toque fora fecha.
    @ViewBuilder private func pitchMenu(anchor: Anchor<CGRect>?) -> some View {
        if showPitchMenu, let anchor {
            GeometryReader { proxy in
                let button = proxy[anchor]
                let size = CGSize(width: 220, height: 118)
                ZStack(alignment: .topLeading) {
                    Color.black.opacity(0.001).onTapGesture { showPitchMenu = false }
                    VStack(spacing: 8) {
                        pitchMenuRow("OCT", value: model.mixer.octave, octave: true)
                        pitchMenuRow("TRS", value: model.mixer.transpose, octave: false)
                    }
                    .padding(10)
                    .frame(width: size.width, height: size.height)
                    .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color(bronzeHex: 0x10131a).opacity(0.97)))
                    .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).stroke(Color(bronzeHex: 0x3ee07a).opacity(0.55), lineWidth: 1))
                    .shadow(color: .black.opacity(0.6), radius: 10, y: 4)
                    .position(x: min(max(button.midX, size.width / 2 + 4), proxy.size.width - size.width / 2 - 4),
                              y: button.maxY + 6 + size.height / 2)
                }
            }
        }
    }

    private func pitchMenuRow(_ title: String, value: Int, octave: Bool) -> some View {
        HStack(spacing: 6) {
            Text(title).font(.bronzeUI(13)).foregroundStyle(Color.bronzeLight).frame(width: 40, alignment: .leading)
            Button("−") { model.shiftGlobalPitch(octave: octave ? -1 : 0, transpose: octave ? 0 : -1) }
                .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: value < 0, size: 18, radius: 8))
                .accessibilityLabel("\(title) menos")
            Text(value > 0 ? "+\(value)" : "\(value)").font(.bronzeUI(16)).monospacedDigit().foregroundStyle(.white)
                .frame(width: 40)
            Button("+") { model.shiftGlobalPitch(octave: octave ? 1 : 0, transpose: octave ? 0 : 1) }
                .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: value > 0, size: 18, radius: 8))
                .accessibilityLabel("\(title) mais")
        }.frame(maxHeight: .infinity)
    }

    private func pitchControls(compact: Bool, buttonWidth: CGFloat) -> some View {
        ForEach(0..<4, id: \.self) { index in
            pitchButton(octave: index < 2, direction: index.isMultiple(of: 2) ? -1 : 1, compact: compact)
                .frame(width: buttonWidth)
        }
    }

    private func stereoButton(compact: Bool, buttonWidth: CGFloat, zoom: CGFloat) -> some View {
        Button(model.mixer.mono ? "MONO" : "STEREO") { model.toggleGlobalMono() }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: model.mixer.mono, size: transportControlFont(compact: compact) * zoom,
                                                radius: BronzePlayerLayout.desktopLook ? 12 : 8))
            .frame(width: buttonWidth * zoom)
    }

    private func settingsButton(_ zoom: CGFloat) -> some View {
        Button(action: openSettings) { Image(systemName: "gearshape") }
            .accessibilityLabel("Settings do aplicativo")
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xffa040), size: 17 * zoom, radius: BronzePlayerLayout.desktopLook ? 12 : 8, idleTint: true))
    }

    private func keyboardTap() { showingKeyboard.toggle() }

    private func togglePadsPage() {
        // Com os Pads + FX na lateral, o botão FX fecha a lateral e abre a página cheia.
        if splitPads { splitPads = false }
        showingPads.toggle()
        model.page = showingPads ? .pads : .modules
    }

    /// iPhone com a tela do Mac: os botões da barra de cima crescem até 40%, no que couber ao lado dos volumes.
    private func headerZoom(width: CGFloat, spacing: CGFloat, signature: CGFloat, stereo: CGFloat) -> CGFloat {
        guard BronzePlayerLayout.scaledDesktop else { return 1 }
        let buttons = (compressForPlaylist ? 52 : 150 + stereo) + signature + 48 * 4 + 78 + 12
        let room = width - 32 - 340 - spacing * (compressForPlaylist ? 8 : 9)
        return min(1.4, max(1, room / buttons))
    }

    private func mixerHeader(compact: Bool, width: CGFloat, height: CGFloat) -> some View {
        let onMac = BronzePlayerLayout.desktopLook
        let controlSpacing: CGFloat = compact || compressForPlaylist ? 5 : (onMac ? min(12, width * 0.006) : 8)
        let signatureWidth: CGFloat = onMac ? min(164, max(116, width * 0.088))
            : (compact ? 88 : min(144, max(110, width * 0.125)))
        let stereoWidth = transportButtonWidth(compact: compact, width: width)
        let zoom = headerZoom(width: width, spacing: controlSpacing, signature: signatureWidth, stereo: stereoWidth)
        let controlHeight = onMac ? BronzeHeaderPanel.controlHeight * zoom : height - (compact ? 6 : 10)
        #if targetEnvironment(macCatalyst)
        let dialSide = min(57, max(35, min(height * 0.59, width * 0.043)))
        #else
        let dialSide: CGFloat = compact ? 24 : 34
        #endif
        return HStack(spacing: onMac ? 0 : controlSpacing) {
            Button(compressForPlaylist ? "FX" : showingPads ? "Módulos" : "Pads - Efects") { togglePadsPage() }
                .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xffa040), active: showingPads,
                                                    size: onMac ? 17 * zoom : (compressForPlaylist ? (compact ? 15 : 20) : BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 13)),
                                                    radius: onMac ? 12 : 8, idleTint: true))
                // Toque longo (clique direito no Mac) abre o mapeamento MIDI do SOLO dos módulos.
                .bronzeTapHold(tap: { togglePadsPage() }, hold: { showSoloLearn = true })
                .frame(width: compressForPlaylist ? (compact ? 36 : 52 * zoom) : onMac ? 150 * zoom : (compact ? 90 : 132), height: controlHeight)
                .accessibilityLabel(showingPads ? "Voltar aos módulos" : "Abrir Pads e Effects")
                .accessibilityAction(named: "Mapear SOLO dos módulos") { showSoloLearn = true }
                .accessibilityIdentifier("bronze.pads.toggle")
                .fullScreenCover(isPresented: $showSoloLearn) { Group { BronzeModuleSoloLearnDialog(model: model) }.bronzePhoneMargins() }
            if onMac { Spacer(minLength: controlSpacing) }
            if !compressForPlaylist {
                stereoButton(compact: compact, buttonWidth: stereoWidth, zoom: zoom)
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
            transportTimeSignature(zoom)
                .frame(width: signatureWidth * zoom, height: controlHeight)
            if onMac { Spacer(minLength: controlSpacing) }
            Button { requestMetronome() } label: { Image(systemName: "metronome") }
                .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: model.metronomeEnabled ? 0x3ee07a : 0x24b8ff), active: model.metronomeEnabled,
                                                    size: 22 * zoom, radius: onMac ? 12 : 8, idleTint: true))
                .frame(width: onMac ? controlHeight : (compact ? 36 : 52), height: controlHeight)
                .bronzeTapHold(tap: { requestMetronome() }, hold: { showClick = true })
                .saturation(model.loopPlaylistSelected || (model.loopPlaying && model.selectedLoop?.isLoop == true) ? 0 : 1)
                .accessibilityIdentifier("bronze.metronome").accessibilityValue(model.metronomeEnabled ? "Ligado" : "Desligado")
            if onMac { Spacer(minLength: controlSpacing) }
            HStack(spacing: 4 * zoom) {
                Button("−") { model.setTempo(model.tempo - 1) }.buttonStyle(BronzeGlassButtonStyle(size: 18 * zoom, radius: onMac ? 12 : 8)).frame(width: onMac ? controlHeight : (compact ? 25 : 34))
                Button { model.tapTempo() } label: {
                    VStack(spacing: 0) {
                        Text(String(format: "%.0f", model.tempo))
                            .font(.bronzeUI(onMac ? 25 * zoom : (compact ? 19 : 26))).monospacedDigit()
                            .foregroundStyle(Color(bronzeHex: 0xffb45c)).shadow(color: Color(bronzeHex: 0xff8a1f).opacity(0.7), radius: 4)
                        Text("BPM").font(.bronzeUI(9 * zoom)).tracking(1.2).foregroundStyle(.white.opacity(0.55))
                    }
                }.buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xffa040), size: 12, radius: onMac ? 12 : 8, idleTint: true))
                    .frame(width: compact ? 57 : 78 * zoom).accessibilityLabel("Tap tempo")
                    .bronzeTapHold(tap: { model.tapTempo() }, hold: { tempoText = String(format: "%.0f", model.tempo); showTempo = true })
                Button("+") { model.setTempo(model.tempo + 1) }.buttonStyle(BronzeGlassButtonStyle(size: 18 * zoom, radius: onMac ? 12 : 8)).frame(width: onMac ? controlHeight : (compact ? 25 : 34))
                settingsButton(zoom).frame(width: onMac ? controlHeight : (compact ? 30 : 40))
            }.frame(height: controlHeight)
        }.padding(.horizontal, onMac ? 0 : 8).modifier(BronzeHeaderPanel())
    }

    private func requestMetronome() {
        if model.loopPlaylistSelected || (model.loopPlaying && model.selectedLoop?.isLoop == true) {
            showMetronomeWarning = true
        } else { model.toggleMetronome() }
    }

    @ViewBuilder private func mixerBus(_ bus: Int, compact: Bool, dialSide: CGFloat) -> some View {
        let title = Text(busNames[bus]).font(.bronzeUI(BronzePlayerLayout.desktopLook ? 12 : (compact ? 8 : 10))).foregroundStyle(.white)
            .lineLimit(1).minimumScaleFactor(0.85)
        let decibels = { (level: Double) in level <= 0 ? "−∞ dB" : String(format: "%.1f dB", -90 + level * 90) }
        let value = Text("-90.0 dB").bronzeLiveSlot {
            BronzeLiveContent(source: model.liveMixerLevels[bus]) { Text(decibels($0)) }
        }
            .font(.bronzeUI(BronzePlayerLayout.desktopLook ? 10 : (compact ? 5 : 8))).foregroundStyle(Color(bronzeHex: busColors[bus])).lineLimit(1)
        let controls = HStack(spacing: compact ? 2 : 4) {
            Color.clear.overlay {
                BronzeLiveContent(source: model.liveMixerLevels[bus]) { level in
                    BronzeEncoder(value: Binding(get: { level }, set: { model.setMixerLevel(bus, value: $0) }),
                        tint: Color(bronzeHex: busColors[bus]), label: "Volume \(busNames[bus])",
                        text: decibels(level), step: 1.0 / 90, showsText: false)
                }
            }
                .frame(width: dialSide, height: dialSide)
                .modifier(BronzeConfigLearn(model: model, target: "output:\(bus)"))
                .opacity(model.mixer.enabled[bus] ? 1 : 0.35)
            Color.clear.overlay { BronzeLiveContent(source: model.outputLevels[bus]) { BronzeMiniMeter(level: $0) } }.frame(width: compact ? 5 : 7, height: min(dialSide, 38))
        }
        VStack(spacing: 1) { title; controls; value }.frame(maxWidth: .infinity)
    }

    private func module(_ index: Int, compact: Bool) -> some View {
        let available = model.moduleIsAvailable(index)
        let config = model.modulePerformance[index]
        let drummer = model.isDrummer(index)
        let vocoder = model.isVocoder(index)
        let sound = index == 6 ? "Bronze B3" : index == 7 ? BronzeSynth.displayName : drummer ? BronzeNativeAppModel.drummerName : vocoder ? BronzeVocoder.displayName : model.moduleSoundFonts[index]?.name ?? "+"
        // Com timbre, o botão fica na mesma cor do timbre dentro da biblioteca (User: roxo).
        let soundTint: UInt32? = drummer ? BronzeNativeAppModel.drummerColor : vocoder ? BronzeVocoder.color : index == 6 || index == 7 || model.moduleSoundFonts[index] == nil ? nil
            : model.catalogSound(forModule: index)?.color ?? 0x7254bb
        let soundAccent = Color(bronzeHex: soundTint ?? BronzeModuleLook.noSound)
        let empty = sound == "+"
        let soundShape = RoundedRectangle(cornerRadius: 7, style: .continuous)
        let headerFont = BronzePlayerLayout.performanceButtonFontSize(compact ? 9 : 12)
        let basePairSpacing: CGFloat = compact ? 4 : 9
        let pairSpacing = BronzePlayerLayout.desktopLook || BronzePlayerLayout.runsOnIPad ? 2 * basePairSpacing + 1 : basePairSpacing
        // iPhone: sem o número do módulo; o espaço dele (texto + espaçamento) vai metade para o Settings
        // e metade para o botão da biblioteca, que ficam mais altos.
        let phone = !BronzePlayerLayout.desktopLook && !BronzePlayerLayout.runsOnIPad
        let numberRoom: CGFloat = phone ? (compact ? 8 : 12) : 0
        return VStack(spacing: compact ? 3 : 6) {
            if !phone {
                Text("\(BronzePlayerLayout.moduleNumber(index))").font(.bronzeUI(compact ? 10 : 14)).foregroundStyle(Color(bronzeHex: 0xd7dce5))
            }
            // Settings em vidro com o laranja da engrenagem do topo e o ícone dos ajustes.
            Button { openModule(index) } label: {
                HStack(spacing: compact ? 3 : 5) {
                    Image(systemName: "slider.horizontal.3").font(.system(size: max(8, headerFont - 1), weight: .bold))
                    Text("Settings")
                }
            }
                .buttonStyle(BronzeGlassButtonStyle(tint: BronzeModuleLook.settings, size: headerFont, radius: 8, idleTint: true))
                .accessibilityLabel("Settings")
                // Toque longo (clique direito no Mac) salva o módulo em Favorites.
                .bronzeTapHold(tap: { openModule(index) }, hold: {
                    if BronzePlayerLayout.isNormal(index) { favoriteModule = index }
                })
                .frame(height: (compact ? 25 : 37) + numberRoom)
                .fullScreenCover(isPresented: Binding(get: { favoriteModule == index }, set: { if !$0 { favoriteModule = nil } })) {
                    Group { BronzeModuleFavoriteDialog(model: model, moduleIndex: index) }.bronzePhoneMargins()
                }
            Text(sound).font(.bronzeUI(empty ? 24 : BronzePlayerLayout.performanceButtonFontSize(compact ? 10 : 12)))
                .lineLimit(BronzePlayerLayout.desktopLook ? 2 : 1).multilineTextAlignment(.center)
                .minimumScaleFactor(BronzePlayerLayout.desktopLook && !BronzePlayerLayout.scaledDesktop ? 0.8 : 0.6)
                .foregroundStyle(empty ? soundAccent : Color.white)
                .padding(.leading, empty ? 0 : (compact ? 7 : 9)).padding(.trailing, BronzePlayerLayout.desktopLook ? 4 : 2)
                .frame(maxWidth: .infinity).frame(height: (compact ? 26 : 37) + numberRoom)
                .background {
                    // Visual estúdio: vidro escuro tingido na cor do timbre, com o LED dele na lateral
                    // (como os timbres da biblioteca). Módulo vazio ("+") fica tracejado.
                    ZStack(alignment: .leading) {
                        Color(bronzeHex: 0x10131a)
                        LinearGradient(colors: [soundAccent.opacity(empty ? 0.06 : 0.36), soundAccent.opacity(0.07)], startPoint: .top, endPoint: .bottom)
                        LinearGradient(colors: [Color.white.opacity(0.1), .clear], startPoint: .top, endPoint: .center)
                        if !empty {
                            Capsule().fill(soundAccent).frame(width: 3).padding(.vertical, compact ? 5 : 8).padding(.leading, 4)
                                .shadow(color: soundAccent, radius: 4)
                        }
                    }
                }
                .clipShape(soundShape)
                .overlay {
                    if empty { soundShape.stroke(soundAccent.opacity(0.55), style: StrokeStyle(lineWidth: 1, dash: [4, 3])) }
                    else { soundShape.stroke(soundAccent.opacity(0.75), lineWidth: 1) }
                }
                .shadow(color: empty ? .clear : soundAccent.opacity(0.35), radius: 6)
                .bronzeTapHold(tap: { openSound(index) }, hold: { model.toggleModuleSolo(index) })
                .accessibilityIdentifier("bronze.sound.\(index)")
                .accessibilityAddTraits(.isButton).accessibilityLabel("Timbre do módulo \(BronzePlayerLayout.moduleNumber(index)): \(sound)")
                .accessibilityAction { openSound(index) }
                .accessibilityAction(named: "Solo") { model.toggleModuleSolo(index) }
            HStack(spacing: 4) {
                VStack(spacing: compact ? 3 : 6) {
                    // Por cima de um espaço vazio: mexer no fader só refaz o próprio fader, não a tela.
                    Color.clear.overlay { BronzeLiveContent(source: model.liveFaders[index]) { fader in
                        // Medidor na cor do timbre (Organ e Synth: o verde do botão deles).
                        BronzeModuleFader(value: Binding(get: { fader }, set: { model.setModuleFader(index, value: $0) }), level: model.moduleLevels[index], label: "Volume do módulo \(BronzePlayerLayout.moduleNumber(index))",
                                          tint: soundTint ?? BronzeModuleLook.noSound, number: phone ? "\(BronzePlayerLayout.moduleNumber(index))" : nil,
                                          lite: model.liteMode)
                    } }
                        .modifier(BronzeLearnOnHold(model: model, target: "fader:\(index)"))
                    Button(model.moduleReceivesNotes(index) ? "ON" : "OFF") { model.toggleModuleEnabled(index) }
                        .buttonStyle(BronzeModuleKeyStyle(tint: BronzeModuleLook.on, active: model.moduleReceivesNotes(index), offTint: BronzeModuleLook.off,
                                                          led: true, size: BronzePlayerLayout.performanceButtonFontSize(compact ? 8 : 11)))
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
                            modBendAction(index, config: config, compact: compact)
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
            .frame(maxWidth: BronzePlayerLayout.desktopLook ? 212 : .infinity)
            .background { BronzeModulePanelFill(radius: compact ? 10 : 14) }
            .saturation(available && (model.soloModule == nil || model.soloModule == index) ? 1 : 0)
            .opacity(available ? 1 : 0.58)
            .disabled(!available)
            .allowsHitTesting(available)
            .padding(.horizontal, BronzePlayerLayout.desktopLook ? 10 : 0)
            .frame(minWidth: 0, maxWidth: .infinity)
    }

    private func modulePair<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        VStack(spacing: 4, content: content)
    }

    /// `detail` aparece embaixo do nome, dentro do botão (quantas oitavas ou semitons andou).
    private func moduleAction(_ name: String, detail: String? = nil, active: Bool, compact: Bool, tint: Color = BronzeModuleLook.on,
                              filled: Bool = false, action: @escaping () -> Void) -> some View {
        let size = BronzePlayerLayout.performanceButtonFontSize(compact ? 7 : 9)
        return Button(action: action) {
            VStack(spacing: -1) {
                Text(name)
                if let detail { Text(detail).font(.bronzeUI(max(6, size - 1))).monospacedDigit() }
            }
        }.buttonStyle(BronzeModuleKeyStyle(tint: tint, active: active, filled: filled, size: size))
    }

    // MOD: tocar liga/desliga a modulação; segurar vira BEND (e segurar de novo volta), que liga
    // e desliga a roda de pitch só neste módulo. O BEND desligado fica salvo no módulo e nos presets.
    private func modBendAction(_ index: Int, config: BronzeModulePerformance, compact: Bool) -> some View {
        let bend = bendPages.contains(index)
        let active = bend ? config.pitchBendOn : config.modulation
        let toggle = {
            edit(index) {
                if bend { $0.pitchBend = $0.pitchBendOn ? false : nil } else { $0.modulation.toggle() }
            }
        }
        return Button(bend ? "BEND" : "MOD", action: toggle)
            .buttonStyle(BronzeModuleKeyStyle(tint: bend ? BronzeModuleLook.bend : BronzeModuleLook.on, active: active,
                                              size: BronzePlayerLayout.performanceButtonFontSize(compact ? 7 : 9)))
            .bronzeTapHold(tap: toggle, hold: {
                if bendPages.contains(index) { bendPages.remove(index) } else { bendPages.insert(index) }
            })
            .accessibilityLabel("\(bend ? "Bend" : "Modulação") do módulo \(BronzePlayerLayout.moduleNumber(index)) \(active ? "ligado" : "desligado"). Segure para \(bend ? "voltar para MOD" : "trocar para BEND").")
            .accessibilityIdentifier("bronze.module.\(index).\(bend ? "bend" : "mod")")
    }

    // Oct+/Oct-: tocar muda a oitava; segurar qualquer um dos dois vira a página
    // para Trs+/Trs- (transposição em semitons, -12...+12) e segurar de novo volta.
    private func pitchAction(_ index: Int, up: Bool, config: BronzeModulePerformance, compact: Bool) -> some View {
        let transpose = transposePages.contains(index)
        let value = transpose ? config.transposeValue : config.octave
        let active = up ? value > 0 : value < 0
        let name = "\(transpose ? "TRS" : "OCT") \(up ? "+" : "−")"
        // Quantas oitavas (ou semitons, no TRS) o módulo andou, embaixo do nome do botão aceso.
        let amount = value > 0 ? "+\(value)" : value < 0 ? "−\(abs(value))" : "0"
        let step = {
            edit(index) {
                if transpose { $0.setTranspose($0.transposeValue + (up ? 1 : -1)) }
                else { $0.octave = up ? min(3, $0.octave + 1) : max(-3, $0.octave - 1) }
            }
        }
        // OCT acende em âmbar e TRS em roxo.
        return moduleAction(name, detail: active ? amount : nil, active: active, compact: compact,
                            tint: transpose ? BronzeModuleLook.transpose : BronzeModuleLook.octave, action: step)
            .bronzeTapHold(tap: step, hold: {
                if transposePages.contains(index) { transposePages.remove(index) } else { transposePages.insert(index) }
            })
            .accessibilityLabel("\(transpose ? "Transpose" : "Oitava") \(up ? "acima" : "abaixo") do módulo \(BronzePlayerLayout.moduleNumber(index)). Segure para \(transpose ? "voltar para Oct" : "trocar para Trs").")
            .accessibilityValue(amount)
            .accessibilityIdentifier("bronze.module.\(index).\(transpose ? "trs" : "oct").\(up ? "up" : "down")")
    }

    private func rangeButton(_ index: Int, low: Bool, note: Int, compact: Bool) -> some View {
        let learning = model.rangeLearnModule == index && model.rangeLearnLow == low
        let name = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][note % 12] + "\(note / 12 - 2)"
        // Clique direito (Mac) ou toque longo (iPad): a faixa volta para A-1..C7.
        return moduleAction(learning ? "…" : name, active: learning, compact: compact, tint: BronzeModuleLook.learn, filled: true) { model.learnRange(module: index, low: low) }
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
                }.buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: copiedPreset == nil ? 0xff4d5e : 0xffd60a), active: copiedPreset != nil,
                                                     size: compact ? 9 : 12, radius: phone ? 7 : 9, filled: true, idleTint: true))
                    .disabled(model.isApplyingSnapshot || showingKeyboard)
                    .contextMenu { Button("Cancelar cópia") { cancelPresetCopy() } }
                ForEach(0..<BronzePlayerLayout.bankCount, id: \.self) { bank in
                    Button(model.presetBankName(bank)) { model.selectPresetBank(bank) }
                        .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: [0x27b9ff, 0xbd63ff, 0x35d273, 0xe8ad70, 0xff5f9e, 0x19c9d8][bank]),
                                                            active: model.presetBank == bank, size: compact ? 11 : 15, radius: phone ? 7 : 9,
                                                            led: !phone && !compact, idleTint: true))
                        .bronzeTapHold(tap: { model.selectPresetBank(bank) }, hold: { bankToRename = bank; bankName = model.presetBankName(bank); bankAdvanced = false; renameBank = true })
                        .accessibilityIdentifier("bronze.bank.\(bank)").accessibilityValue(model.presetBank == bank ? "Selecionado" : "")
                }
                Button(showingKeyboard ? "Presets" : "Keyboard") { keyboardTap() }
                    .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: splitPads ? 0x3ee07a : 0xc04dff), active: showingKeyboard || splitPads,
                                                        size: compact ? 9 : 12, radius: phone ? 7 : 9, idleTint: true))
                    .modifier(BronzeKeyboardHold(enabled: padsSidebarAvailable, tap: keyboardTap, hold: togglePadsSidebar))
                    .accessibilityIdentifier("bronze.keyboardToggle")
                    .accessibilityAction(named: splitPads ? "Fechar Pads e Efeitos ao lado" : "Abrir Pads e Efeitos ao lado") { togglePadsSidebar() }
            }.frame(height: compact ? 26 : 35)
            if showingKeyboard {
                performanceKeyboard
            } else {
                presetGrid(compact: compact)
            }
        }.padding(.horizontal, compact ? 5 : 8).padding(.vertical, phone ? 2 : (compact ? 5 : 8)).modifier(BronzeStudioPanel(radius: phone ? 10 : 14))
    }

    private var performanceKeyboard: some View {
                HStack(spacing: 5) {
                    Color.clear.frame(width: 44).overlay { BronzeLiveContent(source: model.livePitch) { pitch in
                        BronzeKeyboardExpressionWheel(title: "Pitch", mark: "B", value: Binding(get: { pitch }, set: { model.setKeyboardPitch($0) }), spring: true)
                    } }
                    Color.clear.frame(width: 44).overlay { BronzeLiveContent(source: model.liveModulation) { modulation in
                        BronzeKeyboardExpressionWheel(title: "Mod", mark: "K", value: Binding(get: { modulation }, set: { model.setKeyboardModulation($0) }), spring: false)
                    } }
                    // Com a tela dividida (playlist ou Pads + FX ao lado) o teclado fica com cinco oitavas, C1 a C6.
                    BronzePerformanceKeyboard(midiNotes: model.midiKeyboardNotes, range: sidebarOpen ? BronzePerformanceKeyboardView.splitRange : BronzePerformanceKeyboardView.fullRange) { note, pressed, velocity in
                        model.setKeyboardNote(note, pressed: pressed, velocity: velocity)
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
        let active = model.activePreset == index
        let shape = BronzeTheme.buttonShape
        // Preset em vidro escuro com o LED da cor na lateral; o ativo acende com a cor cheia.
        return HStack(spacing: compact ? 6 : 8) {
            Text(String(format: "%02d", index % 16 + 1)).font(.bronzeUI(compact ? 9 : 11)).monospacedDigit()
                .foregroundStyle(active ? Color.black.opacity(0.65) : presetColor.opacity(0.9))
            Text(slot.modules == nil && slot.name == "Empty" ? "Preset" : slot.name).font(.bronzeUI(compact ? 10 : 13)).lineLimit(1).minimumScaleFactor(0.6)
                .foregroundStyle(active ? Color.black : Color.white.opacity(0.88))
                .frame(maxWidth: .infinity, alignment: .leading)
        }.padding(.leading, compact ? 9 : 13).padding(.trailing, 6).frame(maxWidth: .infinity, maxHeight: .infinity)
            .background {
                ZStack(alignment: .leading) {
                    if active {
                        LinearGradient(colors: [presetColor, presetColor.opacity(0.72)], startPoint: .top, endPoint: .bottom)
                        LinearGradient(colors: [Color.white.opacity(0.25), .clear], startPoint: .top, endPoint: .center)
                    } else {
                        Color(bronzeHex: 0x10131a)
                        LinearGradient(colors: [presetColor.opacity(0.16), Color.white.opacity(0.02)], startPoint: .topLeading, endPoint: .bottomTrailing)
                    }
                    Capsule().fill(active ? Color.white.opacity(0.85) : presetColor)
                        .frame(width: 3).padding(.vertical, compact ? 5 : 8).padding(.leading, compact ? 3 : 5)
                        .shadow(color: presetColor, radius: active ? 0 : 4)
                }
            }
            .clipShape(shape)
            .overlay(shape.stroke(active ? presetColor : presetColor.opacity(0.28), lineWidth: 1).allowsHitTesting(false))
            .shadow(color: active ? presetColor.opacity(0.5) : .clear, radius: 8)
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

/// Barra da posição da música no transporte (como a do Spotify): trilho fino, a parte tocada no
/// neon e a bolinha. Com o transporte parado dá para arrastar e escolher de onde a música começa;
/// tocando, ela só acompanha a música e o toque passa para o nome, que abre a playlist.
struct BronzeTransportSeekBar: View {
    /// Só o relógio da música redesenha a barra; o resto chega pronto de quem a desenha,
    /// para o modelo inteiro (CPU, RAM…) não redesenhar a barra a cada mudança.
    @ObservedObject var clock: BronzeLiveValue<Double>
    let duration: Double
    let canSeek: Bool
    let compact: Bool
    let seek: (Double) -> Void
    @State private var dragRatio: Double?

    var body: some View {
        let onMac = BronzePlayerLayout.desktopLook
        let knob: CGFloat = onMac ? 12 : (compact ? 8 : 10)
        let track: CGFloat = onMac ? 4 : (compact ? 2 : 3)
        let pink = Color(bronzeHex: 0xff4fd8)
        let played = min(1, max(0, clock.value / max(0.001, duration)))
        GeometryReader { g in
            let usable = max(1, g.size.width - knob)
            let ratio = dragRatio ?? played
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.16)).frame(height: track)
                Capsule().fill(LinearGradient(colors: [Color(bronzeHex: 0xc04dff), pink], startPoint: .leading, endPoint: .trailing))
                    .frame(width: knob / 2 + usable * ratio, height: track)
                    .shadow(color: pink, radius: 3)
                Circle().fill(Color.white).frame(width: knob, height: knob)
                    .shadow(color: pink.opacity(0.8), radius: 4)
                    .offset(x: usable * ratio)
            }
            .frame(width: g.size.width, height: g.size.height)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { value in
                    let next = min(1, max(0, (value.location.x - knob / 2) / usable))
                    dragRatio = next
                    seek(next * duration)
                }
                .onEnded { _ in dragRatio = nil })
            .allowsHitTesting(canSeek)
        }
        .frame(height: knob + 4)
        .accessibilityElement()
        .accessibilityLabel("Posição da música")
        .accessibilityValue("\(Int(clock.value)) de \(Int(duration)) segundos")
        .accessibilityAdjustableAction { direction in
            guard canSeek else { return }
            seek(clock.value + (direction == .increment ? 5.0 : -5.0))
        }
    }
}

struct BronzeLiveContent<Value: Equatable, Content: View>: View {
    @ObservedObject var source: BronzeLiveValue<Value>
    @ViewBuilder var content: (Value) -> Content
    var body: some View { content(source.value) }
}

extension View {
    /// Valor ao vivo dentro de um lugar de tamanho fixo: a view só reserva o espaço (escondida) e o
    /// conteúdo fica por cima. Assim a mudança do valor não refaz o layout da tela inteira, que no
    /// iPad mais antigo leva mais de meio segundo.
    func bronzeLiveSlot<Live: View>(alignment: Alignment = .center, @ViewBuilder _ live: () -> Live) -> some View {
        hidden().overlay(alignment: alignment, content: live)
    }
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

/// Medidor básico do Modo Lite: uma pista só com a soma L+R, na cor do timbre do módulo (sem cor, o
/// verde/amarelo/laranja de sempre) e o topo vermelho se um lado passar de 0 dB. São camadas que
/// assinam o nível direto: o SwiftUI não refaz nada a cada leitura.
struct BronzeLiteMeter: UIViewRepresentable {
    let level: BronzeLiveValue<SIMD2<Double>>
    var tint: UInt32? = nil

    func makeUIView(context: Context) -> BronzeLiteMeterView { BronzeLiteMeterView(frame: .zero) }
    func updateUIView(_ view: BronzeLiteMeterView, context: Context) {
        view.timbre = tint
        view.follow(level)
    }
}

final class BronzeLiteMeterView: UIView {
    private let bar = CALayer()
    private let gradient = CAGradientLayer()
    private weak var source: BronzeLiveValue<SIMD2<Double>>?
    private var subscription: AnyCancellable?
    private var level: CGFloat = 0
    private var clipping = false
    var timbre: UInt32? { didSet { if oldValue != timbre { applyColors() } } }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        layer.masksToBounds = true
        layer.borderWidth = 0.5
        layer.borderColor = UIColor(white: 0, alpha: 0.7).cgColor
        bar.masksToBounds = true
        gradient.startPoint = CGPoint(x: 0.5, y: 1)
        gradient.endPoint = CGPoint(x: 0.5, y: 0)
        bar.addSublayer(gradient)
        layer.addSublayer(bar)
        applyColors()
    }

    required init?(coder: NSCoder) { fatalError("BronzeLiteMeterView não usa storyboard") }

    func follow(_ next: BronzeLiveValue<SIMD2<Double>>) {
        guard next !== source else { return }
        source = next
        subscription = next.$value.sink { [weak self] value in self?.show(left: value.x, right: value.y) }
    }

    private func show(left: Double, right: Double) {
        let position = CGFloat(BronzeMeterDisplay.position(peak: (left + right) / 2))
        let clips = left > 1 || right > 1
        if clips != clipping { clipping = clips; applyColors() }
        guard abs(position - level) > 0.001 else { return }
        level = position
        place(animated: true)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        layer.cornerRadius = bounds.width / 2
        place(animated: false)
    }

    /// A barra sobe e o degradê fica parado: cada cor continua sempre na mesma altura.
    private func place(animated: Bool) {
        let height = bounds.height * level
        CATransaction.begin()
        if animated {
            CATransaction.setAnimationDuration(0.09)
            CATransaction.setAnimationTimingFunction(CAMediaTimingFunction(name: .linear))
        } else {
            CATransaction.setDisableActions(true)
        }
        bar.frame = CGRect(x: 0, y: bounds.height - height, width: bounds.width, height: height)
        bar.cornerRadius = min(bounds.width, height) / 2
        gradient.frame = CGRect(x: 0, y: height - bounds.height, width: bounds.width, height: bounds.height)
        CATransaction.commit()
    }

    private func applyColors() {
        func color(_ hex: UInt32) -> CGColor {
            UIColor(red: CGFloat(hex >> 16 & 255) / 255, green: CGFloat(hex >> 8 & 255) / 255, blue: CGFloat(hex & 255) / 255, alpha: 1).cgColor
        }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        if let timbre {
            let base = BronzeFireMeter.shade(timbre, 0, toward: 0)
            gradient.colors = [BronzeFireMeter.shade(timbre, 0.3, toward: 0), base, clipping ? color(0xff3e32) : base]
            gradient.locations = [0, 0.883, 1]
            layer.backgroundColor = BronzeFireMeter.shade(timbre, 0.92, toward: 0)
        } else {
            gradient.colors = [color(0x00e568), color(0x79f52a), color(0xffe633), color(0xffe633), color(0xff981a),
                               color(clipping ? 0xff3e32 : 0xff981a)]
            gradient.locations = [0, 0.767, 0.767, 0.883, 0.883, 1]
            layer.backgroundColor = UIColor.black.cgColor
        }
        CATransaction.commit()
    }
}

/// Display de acordes no lugar da logo. Assina o acorde direto, pelo mesmo motivo do teclado.
struct BronzeChordLabel: UIViewRepresentable {
    let chord: BronzeLiveValue<String>
    let size: CGFloat

    func makeUIView(context: Context) -> BronzeChordLabelView { BronzeChordLabelView(frame: .zero) }
    func updateUIView(_ view: BronzeChordLabelView, context: Context) {
        view.label.font = UIFont(name: "JetBrainsMono-ExtraBold", size: size) ?? .systemFont(ofSize: size, weight: .heavy)
        view.follow(chord)
    }
}

/// O texto fica dentro de uma view sem tamanho próprio: mudar o acorde não mexe no layout em volta.
final class BronzeChordLabelView: UIView {
    let label = UILabel()
    private weak var source: BronzeLiveValue<String>?
    private var subscription: AnyCancellable?

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        label.textAlignment = .center
        label.adjustsFontSizeToFitWidth = true
        label.minimumScaleFactor = 0.5
        label.baselineAdjustment = .alignCenters
        label.textColor = UIColor(Color.bronzeLight)
        addSubview(label)
    }

    required init?(coder: NSCoder) { fatalError("BronzeChordLabelView não usa storyboard") }

    override func layoutSubviews() {
        super.layoutSubviews()
        label.frame = bounds
    }

    func follow(_ next: BronzeLiveValue<String>) {
        guard next !== source else { return }
        source = next
        subscription = next.$value.sink { [weak self] chord in self?.label.text = chord.isEmpty ? "–" : chord }
    }
}

struct BronzeModuleFader: View {
    @Binding var value: Double
    @ObservedObject private var appearance = BronzeAppearance.shared
    let level: BronzeLiveValue<SIMD2<Double>>
    let label: String
    /// Bronze Drummer: um toque não pula o fader; ele só anda arrastando, a partir de onde está.
    var dragOnly = false
    /// Cor do timbre do módulo: a chama do medidor fica nessa cor (sem ela, fogo laranja).
    var tint: UInt32? = nil
    /// Celular: número do módulo pequeno à esquerda do fader, um pouco acima do dB.
    var number: String? = nil
    /// Modo Lite: medidor básico, na mesma cor, no lugar da chama animada.
    var lite = false
    @State private var dragStart: Double?
    /// Posição desenhada enquanto o dedo arrasta: só o fader se redesenha, a tela espera soltar.
    @State private var live: Double?
    @GestureState private var touching = false
    private func finishDrag() {
        live = nil
        if dragStart != nil { dragStart = nil; BronzeInteraction.end() }
    }
    private var displayValue: String {
        let value = live ?? value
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
                                .offset(y: (1 - (live ?? value) / BronzeModuleGain.maximumValue) * travel)
                        }.frame(width: laneWidth).frame(maxHeight: .infinity)
                        // Um medidor só: soma L+R na largura dos dois.
                        Group {
                            if lite {
                                BronzeLiteMeter(level: level, tint: tint).allowsHitTesting(false)
                            } else {
                                BronzeLiveContent(source: level) { BronzeFireMeter(level: $0.x, rightLevel: $0.y, tint: tint, mono: true) }
                            }
                        }.frame(width: meterWidth)
                    }
                }.frame(width: width).frame(maxWidth: .infinity).contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: dragOnly ? 6 : 0).updating($touching) { _, active, _ in active = true }.onChanged { gesture in
                        if dragOnly {
                            let start = dragStart ?? value
                            if dragStart == nil { dragStart = start; BronzeInteraction.begin() }
                            let moved = -gesture.translation.height / travel * BronzeModuleGain.maximumValue
                            let next = min(BronzeModuleGain.maximumValue, max(0, start + moved))
                            live = next
                            BronzeInteraction.write { value = next }
                        } else {
                            let position = min(1, max(0, 1 - (gesture.location.y - handleHeight / 2) / travel))
                            value = position * BronzeModuleGain.maximumValue
                        }
                    }.onEnded { _ in finishDrag() })
                    .onChange(of: touching) { active in if !active { finishDrag() } }
                    .onDisappear { finishDrag() }
                    .overlay(alignment: .bottomLeading) {
                        if let number {
                            // Centro do espaço livre à esquerda da alça.
                            let free = max(8, (proxy.size.width - width) / 2 + (laneWidth - handleWidth) / 2)
                            Text(number).font(.bronzeUI(10)).foregroundStyle(Color(bronzeHex: 0xd7dce5))
                                .fixedSize().frame(width: free).allowsHitTesting(false)
                        }
                    }
            }
            Group {
                if dragOnly { Text("+88.8 dB").bronzeLiveSlot { Text(displayValue).fixedSize() } } else { Text(displayValue) }
            }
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
private struct BronzePitchMenuAnchor: PreferenceKey {
    static var defaultValue: Anchor<CGRect>? = nil
    static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) { value = value ?? nextValue() }
}

private struct BronzeRecSlot: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let size: CGFloat
    let width: CGFloat
    var body: some View {
        if model.recordingAvailable || model.recording {
            BronzeRecButton(model: model, size: size).frame(width: width)
        }
        #if !BRONZE_AUDIO_UNIT
        // CAM à direita do REC, sempre visível: a tela toda vira a câmera, com o teclado e o display de acordes por cima.
        // Sem biblioteca desbloqueada a câmera abre sem o REC. Abre pelo UIKit para poder girar sem refazer o player.
        Button("CAM") { BronzeCameraPresenter.open(model: model) }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x27b9ff), active: false, size: size,
                                                radius: BronzePlayerLayout.desktopLook ? 10 : 7, filled: true, idleTint: true))
            .disabled(model.recording)
            .frame(width: width)
            .accessibilityIdentifier("bronze.transport.cam")
        #endif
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
                .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xff4d5e), active: model.recording, size: size,
                                                    radius: BronzePlayerLayout.desktopLook ? 10 : 7, filled: true, idleTint: true))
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
