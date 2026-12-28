import Combine
import SwiftUI
import UIKit

struct BronzeSkiaControl: View {
    enum Kind { case knob, fader }

    let kind: Kind
    @Binding var value: Double
    var accent: UIColor = UIColor(red: 0.80, green: 0.42, blue: 0.18, alpha: 1)
    var accessibilityLabel: String
    var displayValue: String? = nil
    var definition: BronzeProcessorParameter? = nil
    var body: some View {
        if kind == .knob {
            BronzeDial(value: $value, tint: Color(accent), label: accessibilityLabel, displayValue: displayValue, definition: definition)
        } else {
            BronzeSkiaNativeControl(kind: kind, value: $value, accent: accent, accessibilityLabel: accessibilityLabel)
        }
    }
}

struct BronzeSkiaNativeControl: UIViewRepresentable {
    typealias Kind = BronzeSkiaControl.Kind

    let kind: Kind
    @Binding var value: Double
    var accent: UIColor = UIColor(red: 0.80, green: 0.42, blue: 0.18, alpha: 1)
    var accessibilityLabel: String

    func makeUIView(context: Context) -> BronzeSkiaControlView {
        let view = BronzeSkiaControlView(frame: .zero)
        view.controlKind = kind == .knob ? .knob : .fader
        view.accentColor = accent
        view.accessibilityLabel = accessibilityLabel
        view.onValueChanged = { normalizedValue in
            context.coordinator.update(normalizedValue)
        }
        return view
    }

    func updateUIView(_ view: BronzeSkiaControlView, context: Context) {
        context.coordinator.parent = self
        view.controlKind = kind == .knob ? .knob : .fader
        view.accentColor = accent
        view.accessibilityLabel = accessibilityLabel
        view.normalizedValue = value
    }

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    final class Coordinator {
        var parent: BronzeSkiaNativeControl

        init(_ parent: BronzeSkiaNativeControl) { self.parent = parent }

        func update(_ value: CGFloat) {
            parent.value = Double(value)
        }
    }
}

private struct BronzeConfigurationBordersKey: EnvironmentKey {
    static let defaultValue = false
}

private struct BronzeContentSizeKey: EnvironmentKey {
    static let defaultValue = CGSize(width: 1024, height: 720)
}

struct BronzeParameterDialSize: ViewModifier {
    @Environment(\.bronzeContentSize) private var contentSize
    var regular: CGFloat = 176
    var compact: CGFloat = 144

    func body(content: Content) -> some View {
        let side = min(regular, max(40, contentSize.height - 90), max(40, contentSize.width / 5 - 48))
        content.frame(width: side, height: side)
    }
}

extension EnvironmentValues {
    var bronzeContentSize: CGSize {
        get { self[BronzeContentSizeKey.self] }
        set { self[BronzeContentSizeKey.self] = newValue }
    }
    var bronzeConfigurationBorders: Bool {
        get { self[BronzeConfigurationBordersKey.self] }
        set { self[BronzeConfigurationBordersKey.self] = newValue }
    }
}

enum BronzeTheme {
    /// Visual novo (grafite + cartões). Para voltar ao visual clássico, troque
    /// `modernDefault` para false (ou grave `bronze.visual.classic` = true).
    static let modernDefault = true
    static let modern = modernDefault && !UserDefaults.standard.bool(forKey: "bronze.visual.classic")
    static let buttonCornerRadius: CGFloat = modern ? 9 : 7
    static let buttonShape = RoundedRectangle(cornerRadius: buttonCornerRadius, style: .continuous)
    static let surface = Color(bronzeHex: modern ? 0x0A0C11 : 0x0F0F0F)
    static let configurationField = Color(bronzeHex: modern ? 0x2B3142 : 0x494949).opacity(0.76)
    static let playerPanel = Color(bronzeHex: modern ? 0x131722 : 0x171717)
    static let panelBorder = Color(bronzeHex: 0x262C3B)
    static let musicBackground = Color(bronzeHex: modern ? 0x2A1430 : 0x380d1b)
    static let recordingBackground = Color(bronzeHex: 0x7A1414)
}

/// Fills the screen behind safe areas and rounded device corners without a frame.
struct BronzeScreenBackground: View {
    var color = BronzeTheme.surface
    var body: some View {
        color.ignoresSafeArea().allowsHitTesting(false).accessibilityHidden(true)
    }
}

/// Fundo dos cartões dos módulos, escolhido em Config › Background Módulos.
struct BronzeModulePanelFill: View {
    let radius: CGFloat
    @ObservedObject private var appearance = BronzeAppearance.shared
    var body: some View {
        RoundedRectangle(cornerRadius: radius, style: .continuous).fill(Color(bronzeHex: appearance.modules))
    }
}

struct BronzePanel<Content: View>: View {
    let content: Content

    init(@ViewBuilder content: () -> Content) {
        self.content = content()
    }

    var body: some View {
        content
            .padding(8)
            .background(BronzeTheme.surface)
            .clipShape(RoundedRectangle(cornerRadius: 8))
    }
}

extension Color {
    static let bronze = Color(red: 0.80, green: 0.42, blue: 0.18)
    static let bronzeLight = Color(red: 0.94, green: 0.68, blue: 0.40)
    static let bronzeBackground = BronzeTheme.surface
}

struct BronzePerformanceKeyboard: UIViewRepresentable {
    /// Notas do teclado MIDI. A view assina direto: passando pelo SwiftUI, cada note on/off refazia o
    /// layout da tela inteira e no iPad antigo travava o RTA e os medidores.
    var midiNotes: BronzeLiveValue<Set<Int>>? = nil
    /// Notas do teclado: as 88 (A-1 a C7) ou só C1 a C6 com a tela dividida.
    var range: ClosedRange<Int> = BronzePerformanceKeyboardView.fullRange
    /// Bronze B3: teclas de órgão (marfim e pretas) no lugar do neon.
    var organ = false
    let onNote: (_ note: Int, _ pressed: Bool, _ velocity: Int) -> Void

    func makeUIView(context: Context) -> BronzePerformanceKeyboardView {
        let view = BronzePerformanceKeyboardView(frame: .zero)
        view.organStyle = organ
        view.onNote = onNote
        view.noteRange = range
        return view
    }

    func updateUIView(_ view: BronzePerformanceKeyboardView, context: Context) {
        view.organStyle = organ
        view.onNote = onNote
        view.noteRange = range
        view.follow(midiNotes)
    }

    static func dismantleUIView(_ view: BronzePerformanceKeyboardView, coordinator: ()) {
        view.releaseAllNotes()
    }
}

/// Teclado da tela em roxo neon. As brancas mostram um degradê que passa devagar por violeta,
/// magenta e azul (camada animada pelo Core Animation, sem redesenhar nada); por cima, num canvas
/// transparente, ficam as divisões, as pretas, os nomes e as teclas tocadas.
extension Notification.Name {
    /// Config › Modo Lite ligado ou desligado (o valor fica em UserDefaults "bronze.liteMode").
    static let bronzeLiteModeChanged = Notification.Name("bronze.liteModeChanged")
}

final class BronzePerformanceKeyboardView: UIView {
    static let fullRange = 21...108
    /// Tela dividida (playlist ou Pads + FX ao lado): cinco oitavas, C1 a C6.
    static let splitRange = 36...96
    /// Cada nota MIDI redesenha só as teclas que mudaram: redesenhar as 88 (sombras e degradês) a cada
    /// note on/off travava a tela por um instante (teclado acendendo atrasado, RTA do EQ engasgando).
    var midiNotes: Set<Int> = [] { didSet { if oldValue != midiNotes { invalidate(oldValue.symmetricDifference(midiNotes)) } } }
    private weak var midiSource: BronzeLiveValue<Set<Int>>?
    private var midiSubscription: AnyCancellable?
    func follow(_ source: BronzeLiveValue<Set<Int>>?) {
        guard source !== midiSource else { return }
        midiSource = source
        midiSubscription = source?.$value.sink { [weak self] notes in self?.midiNotes = notes }
        if source == nil { midiNotes = [] }
    }
    var noteRange: ClosedRange<Int> = BronzePerformanceKeyboardView.fullRange {
        didSet {
            guard oldValue != noteRange else { return }
            releaseAllNotes()
            accessibilityLabel = "Teclado de \(noteRange.count) teclas"
            rebuildKeyRects()
        }
    }
    var onNote: ((_ note: Int, _ pressed: Bool, _ velocity: Int) -> Void)?
    /// Manuais do Bronze B3: marfim e pretas de órgão, frente reta, sem o degradê neon.
    var organStyle = false {
        didSet { if oldValue != organStyle { applyStyle() } }
    }
    /// Modo Lite (Config): o teclado antigo, brancas escuras e pretas claras, sem neon nem sombras.
    /// Todo teclado segue sozinho a chave salva em Config, inclusive o da CAM.
    static let liteModeKey = "bronze.liteMode"
    private var liteStyle = UserDefaults.standard.bool(forKey: BronzePerformanceKeyboardView.liteModeKey) {
        didSet { if oldValue != liteStyle { applyStyle() } }
    }
    private var classicStyle: Bool { liteStyle && !organStyle }

    private var firstNote: Int { noteRange.lowerBound }
    private var lastNote: Int { noteRange.upperBound }
    private let blackOffsets: Set<Int> = [1, 3, 6, 8, 10]
    private var whiteRects: [Int: CGRect] = [:]
    private var blackRects: [Int: CGRect] = [:]
    private var touchNotes: [ObjectIdentifier: Int] = [:]
    private var noteTouchCounts: [Int: Int] = [:]
    private let neon = CAGradientLayer()
    private let canvas = BronzeKeyboardCanvas()
    private var neonSize: CGSize = .zero
    private static let neonCycle: [UInt32] = [0x7c3aff, 0xc04dff, 0xff4fd8, 0xa855ff, 0x5b6cff, 0x8b3dff]

    private static func color(_ hex: UInt32, _ alpha: CGFloat = 1) -> UIColor {
        UIColor(red: CGFloat((hex >> 16) & 0xff) / 255, green: CGFloat((hex >> 8) & 0xff) / 255,
                blue: CGFloat(hex & 0xff) / 255, alpha: alpha)
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isMultipleTouchEnabled = true
        isExclusiveTouch = false
        backgroundColor = Self.color(0x0b0614)
        layer.cornerRadius = 6
        layer.masksToBounds = true
        // Duas voltas do ciclo de cores: a camada anda uma largura e recomeça sem emenda.
        let cycle = Self.neonCycle + Self.neonCycle + [Self.neonCycle[0]]
        neon.colors = cycle.map { Self.color($0).cgColor }
        neon.startPoint = CGPoint(x: 0, y: 0.5)
        neon.endPoint = CGPoint(x: 1, y: 0.5)
        layer.addSublayer(neon)
        canvas.isUserInteractionEnabled = false
        canvas.isOpaque = false
        canvas.backgroundColor = .clear
        canvas.contentMode = .redraw
        canvas.painter = { [weak self] context in self?.paint(context) }
        addSubview(canvas)
        accessibilityLabel = "Teclado de \(noteRange.count) teclas"
        isAccessibilityElement = true
        accessibilityIdentifier = "bronze.performance.keyboard"
        NotificationCenter.default.addObserver(self, selector: #selector(restartNeon),
                                               name: UIApplication.willEnterForegroundNotification, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(restartNeon),
                                               name: UIAccessibility.reduceMotionStatusDidChangeNotification, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(liteModeChanged),
                                               name: .bronzeLiteModeChanged, object: nil)
        applyStyle()
    }

    @objc private func liteModeChanged() {
        liteStyle = UserDefaults.standard.bool(forKey: Self.liteModeKey)
    }

    private func applyStyle() {
        neon.isHidden = organStyle || liteStyle
        backgroundColor = organStyle ? Self.color(0x120a06) : (liteStyle ? .black : Self.color(0x0b0614))
        layer.cornerRadius = organStyle ? 2 : (liteStyle ? 0 : 6)
        restartNeon()
        canvas.setNeedsDisplay()
    }

    required init?(coder: NSCoder) {
        fatalError("BronzePerformanceKeyboardView não usa storyboard")
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        canvas.frame = bounds
        if neonSize != bounds.size {
            neonSize = bounds.size
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            neon.frame = CGRect(x: 0, y: 0, width: bounds.width * 2, height: bounds.height)
            CATransaction.commit()
            restartNeon()
        }
        rebuildKeyRects()
    }

    @objc private func restartNeon() {
        neon.removeAnimation(forKey: "drift")
        guard !organStyle, !liteStyle, window != nil, bounds.width > 0, !UIAccessibility.isReduceMotionEnabled else { return }
        let drift = CABasicAnimation(keyPath: "transform.translation.x")
        drift.fromValue = 0
        drift.toValue = -bounds.width
        drift.duration = 16
        drift.repeatCount = .infinity
        drift.isRemovedOnCompletion = false
        neon.add(drift, forKey: "drift")
    }

    private func isHeld(_ note: Int) -> Bool { (noteTouchCounts[note] ?? 0) > 0 || midiNotes.contains(note) }

    /// Margem das pretas: a sombra da tecla tocada (desfoque 12) passa da borda.
    private static let blackKeyMargin: CGFloat = 16

    private func invalidate<Notes: Sequence>(_ notes: Notes) where Notes.Element == Int {
        for note in notes {
            if let key = blackRects[note] {
                canvas.setNeedsDisplay(key.insetBy(dx: -Self.blackKeyMargin, dy: -Self.blackKeyMargin))
            } else if let key = whiteRects[note] {
                // A divisão desenhada na borda passa meio ponto para a vizinha.
                canvas.setNeedsDisplay(key.insetBy(dx: -2, dy: 0))
            }
        }
    }

    private func paint(_ context: CGContext) {
        context.setAllowsAntialiasing(true)
        let space = CGColorSpaceCreateDeviceRGB()
        func vertical(_ colors: [UIColor], _ locations: [CGFloat], in rect: CGRect) {
            guard let gradient = CGGradient(colorsSpace: space, colors: colors.map(\.cgColor) as CFArray, locations: locations) else { return }
            context.saveGState()
            context.clip(to: rect)
            context.drawLinearGradient(gradient, start: CGPoint(x: rect.midX, y: rect.minY), end: CGPoint(x: rect.midX, y: rect.maxY), options: [])
            context.restoreGState()
        }
        // Só o pedaço invalidado é redesenhado: as teclas fora dele ficam como estão.
        let dirty = context.boundingBoxOfClipPath
        if organStyle { paintOrgan(context, dirty: dirty, vertical: vertical); return }
        if classicStyle { paintClassic(context, dirty: dirty); return }
        let separator = Self.color(0x0b0614, 0.92)
        for note in whiteRects.keys.sorted() {
            guard let key = whiteRects[note], key.insetBy(dx: -1, dy: 0).intersects(dirty) else { continue }
            let held = isHeld(note)
            // Profundidade: mais escura no fundo, um brilho perto da ponta e a borda da frente.
            vertical([UIColor(white: 0, alpha: 0.42), UIColor(white: 0, alpha: 0.04), UIColor(white: 1, alpha: 0.10), UIColor(white: 0, alpha: 0.38)],
                     [0, 0.5, 0.9, 1], in: key)
            // Pressionada: laranja fogo (as cores da chama do medidor).
            if held { vertical([Self.color(0xffd54a, 0.92), Self.color(0xff6a00, 0.95), Self.color(0xff4300)], [0, 0.55, 1], in: key) }
            context.setFillColor(separator.cgColor)
            context.fill(CGRect(x: key.maxX - 0.75, y: key.minY, width: 1.5, height: key.height))
            if note % 12 == 0 || note == firstNote || note == lastNote {
                let pitch = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][note % 12]
                let name = NSMutableAttributedString(string: "\(pitch)\(note / 12 - 2)", attributes: [
                    .font: UIFont.monospacedSystemFont(ofSize: 9, weight: .bold),
                    .foregroundColor: held ? Self.color(0x3a1000) : UIColor(white: 1, alpha: 0.85)
                ])
                // "A-1": o "-" da fonte mono é tão largo quanto uma letra e jogava o 1 para fora da
                // tecla; com o espaço apertado antes e depois dele o nome cabe.
                let minus = (name.string as NSString).range(of: "-")
                if minus.location != NSNotFound {
                    name.addAttribute(.kern, value: -1.6, range: NSRange(location: minus.location - 1, length: 2))
                }
                name.draw(at: CGPoint(x: key.minX + 3, y: key.maxY - 17))
            }
        }
        // Sombra do tampo sobre as teclas.
        vertical([UIColor(white: 0, alpha: 0.55), UIColor(white: 0, alpha: 0)], [0, 1],
                 in: CGRect(x: 0, y: 0, width: bounds.width, height: min(10, bounds.height * 0.08)))
        for note in blackRects.keys.sorted() {
            guard let key = blackRects[note], key.insetBy(dx: -Self.blackKeyMargin, dy: -Self.blackKeyMargin).intersects(dirty) else { continue }
            let held = isHeld(note)
            let body = key.insetBy(dx: 0.5, dy: 0)
            let path = UIBezierPath(roundedRect: body, byRoundingCorners: [.bottomLeft, .bottomRight], cornerRadii: CGSize(width: 3, height: 3))
            context.saveGState()
            context.setShadow(offset: CGSize(width: 0, height: held ? 0 : 2), blur: held ? 12 : 4,
                              color: held ? Self.color(0xff5a00, 0.95).cgColor : UIColor(white: 0, alpha: 0.6).cgColor)
            Self.color(held ? 0xff6a00 : 0x120a20).setFill()
            path.fill()
            context.restoreGState()
            context.saveGState()
            path.addClip()
            if held {
                vertical([Self.color(0xffd54a), Self.color(0xff6a00), Self.color(0xd61f0a)], [0, 0.55, 1], in: body)
            } else {
                vertical([Self.color(0x2c1d48), Self.color(0x140b24), Self.color(0x07040d)], [0, 0.7, 1], in: body)
                // Frente da tecla (a rampa de baixo) um pouco mais clara.
                let front = CGRect(x: body.minX, y: body.maxY - body.height * 0.13, width: body.width, height: body.height * 0.13)
                vertical([UIColor(white: 1, alpha: 0.10), UIColor(white: 1, alpha: 0.03)], [0, 1], in: front)
            }
            // Reflexo vertical do lado esquerdo.
            context.setFillColor(UIColor(white: 1, alpha: held ? 0.35 : 0.10).cgColor)
            context.fill(CGRect(x: body.minX + body.width * 0.18, y: body.minY + 3, width: max(1, body.width * 0.1), height: body.height * 0.68))
            context.restoreGState()
            (held ? Self.color(0xffb36b, 0.95) : Self.color(0xc58cff, 0.35)).setStroke()
            path.lineWidth = 0.8
            path.stroke()
        }
    }

    /// Modo Lite: o teclado de antes do visual estúdio. Brancas escuras, pretas claras e verde
    /// na tecla tocada; só degradês simples e contornos, sem sombra nem brilho.
    private func paintClassic(_ context: CGContext, dirty: CGRect) {
        let space = CGColorSpaceCreateDeviceRGB()
        let idle = CGGradient(colorsSpace: space, colors: [UIColor(white: 0.02, alpha: 1), UIColor(white: 0.16, alpha: 1),
                                                           UIColor(white: 0.025, alpha: 1)].map(\.cgColor) as CFArray, locations: nil)
        let pressed = CGGradient(colorsSpace: space, colors: [UIColor(red: 0.41, green: 0.97, blue: 0.59, alpha: 1),
                                                              UIColor(red: 0.08, green: 0.65, blue: 0.29, alpha: 1)].map(\.cgColor) as CFArray, locations: nil)
        for note in whiteRects.keys.sorted() {
            guard let key = whiteRects[note], key.insetBy(dx: -1, dy: 0).intersects(dirty) else { continue }
            let held = isHeld(note)
            let body = key.insetBy(dx: 0.6, dy: 0.5)
            context.saveGState()
            context.clip(to: body)
            if let gradient = held ? pressed : idle {
                context.drawLinearGradient(gradient, start: CGPoint(x: key.minX, y: 0), end: CGPoint(x: key.maxX, y: 0), options: [])
            }
            context.restoreGState()
            context.setStrokeColor(UIColor.darkGray.cgColor)
            context.stroke(body, width: 1)
            if note % 12 == 0 || note == firstNote || note == lastNote {
                let pitch = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][note % 12]
                let name = NSMutableAttributedString(string: "\(pitch)\(note / 12 - 2)", attributes: [
                    .font: UIFont.monospacedSystemFont(ofSize: 9, weight: .bold),
                    .foregroundColor: UIColor.lightGray
                ])
                let minus = (name.string as NSString).range(of: "-")
                if minus.location != NSNotFound {
                    name.addAttribute(.kern, value: -1.6, range: NSRange(location: minus.location - 1, length: 2))
                }
                name.draw(at: CGPoint(x: key.minX + 3, y: key.maxY - 17))
            }
        }
        for note in blackRects.keys.sorted() {
            guard let key = blackRects[note], key.insetBy(dx: -2, dy: -2).intersects(dirty) else { continue }
            let path = UIBezierPath(roundedRect: key.insetBy(dx: 0.5, dy: 0), byRoundingCorners: [.bottomLeft, .bottomRight],
                                    cornerRadii: CGSize(width: 2, height: 2))
            (isHeld(note) ? UIColor(red: 0.34, green: 0.84, blue: 0.47, alpha: 1) : UIColor(white: 0.9, alpha: 1)).setFill()
            path.fill()
            UIColor.darkGray.setStroke()
            path.lineWidth = 0.8
            path.stroke()
        }
    }

    /// Teclas de órgão: marfim com a frente reta ("waterfall") e pretas brilhantes; tocada fica laranja fogo como no teclado principal.
    private func paintOrgan(_ context: CGContext, dirty: CGRect, vertical: ([UIColor], [CGFloat], CGRect) -> Void) {
        let separator = Self.color(0x2a1a10, 0.85)
        for note in whiteRects.keys.sorted() {
            guard let key = whiteRects[note], key.insetBy(dx: -1, dy: 0).intersects(dirty) else { continue }
            let held = isHeld(note)
            let body = key.insetBy(dx: 0.6, dy: 0)
            if held {
                vertical([Self.color(0xffd54a), Self.color(0xff6a00), Self.color(0xff4300)], [0, 0.6, 1], body)
            } else {
                vertical([Self.color(0xcfc4ad), Self.color(0xf3ecdc), Self.color(0xfbf6ea), Self.color(0xe2d7bf)], [0, 0.12, 0.8, 1], body)
            }
            // Frente reta da tecla, um pouco mais escura.
            let front = CGRect(x: body.minX, y: body.maxY - max(4, body.height * 0.07), width: body.width, height: max(4, body.height * 0.07))
            vertical(held ? [Self.color(0xd84a00), Self.color(0xa83200)] : [Self.color(0xd8ccb2), Self.color(0xb5a888)], [0, 1], front)
            context.setFillColor(separator.cgColor)
            context.fill(CGRect(x: key.maxX - 0.6, y: key.minY, width: 1.2, height: key.height))
            if note % 12 == 0 {
                let pitch = NSAttributedString(string: "C\(note / 12 - 2)", attributes: [
                    .font: UIFont.monospacedSystemFont(ofSize: 8, weight: .bold),
                    .foregroundColor: held ? Self.color(0x3a1000) : Self.color(0x6b5a44, 0.8)
                ])
                pitch.draw(at: CGPoint(x: key.minX + 2.5, y: key.maxY - max(4, key.height * 0.07) - 12))
            }
        }
        // Sombra do frontal de madeira sobre as teclas.
        vertical([UIColor(white: 0, alpha: 0.6), UIColor(white: 0, alpha: 0)], [0, 1],
                 CGRect(x: 0, y: 0, width: bounds.width, height: min(9, bounds.height * 0.1)))
        for note in blackRects.keys.sorted() {
            guard let key = blackRects[note], key.insetBy(dx: -Self.blackKeyMargin, dy: -Self.blackKeyMargin).intersects(dirty) else { continue }
            let held = isHeld(note)
            let body = key.insetBy(dx: 0.4, dy: 0)
            let path = UIBezierPath(roundedRect: body, byRoundingCorners: [.bottomLeft, .bottomRight], cornerRadii: CGSize(width: 1.5, height: 1.5))
            context.saveGState()
            context.setShadow(offset: CGSize(width: 0, height: held ? 0 : 2), blur: held ? 10 : 3,
                              color: held ? Self.color(0xff5a00, 0.9).cgColor : UIColor(white: 0, alpha: 0.7).cgColor)
            Self.color(held ? 0xff6a00 : 0x0c0c0e).setFill()
            path.fill()
            context.restoreGState()
            context.saveGState()
            path.addClip()
            if held {
                vertical([Self.color(0xffd54a), Self.color(0xff6a00), Self.color(0xd61f0a)], [0, 0.55, 1], body)
            } else {
                vertical([Self.color(0x2a2a2f), Self.color(0x101013), Self.color(0x050506)], [0, 0.75, 1], body)
                let front = CGRect(x: body.minX, y: body.maxY - body.height * 0.12, width: body.width, height: body.height * 0.12)
                vertical([UIColor(white: 1, alpha: 0.14), UIColor(white: 1, alpha: 0.04)], [0, 1], front)
            }
            context.setFillColor(UIColor(white: 1, alpha: held ? 0.35 : 0.16).cgColor)
            context.fill(CGRect(x: body.minX + body.width * 0.2, y: body.minY + 3, width: max(1, body.width * 0.12), height: body.height * 0.7))
            context.restoreGState()
        }
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) { update(touches) }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) { update(touches) }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { end(touches) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { end(touches) }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        if window == nil { releaseAllNotes() } else { restartNeon() }
    }

    func releaseAllNotes() {
        let sounding = noteTouchCounts.filter { $0.value > 0 }.map(\.key)
        touchNotes.removeAll()
        noteTouchCounts.removeAll()
        for note in sounding { onNote?(note, false, 0) }
        canvas.setNeedsDisplay()
    }

    private func update(_ touches: Set<UITouch>) {
        var changed = Set<Int>()
        for touch in touches {
            let identifier = ObjectIdentifier(touch)
            let point = touch.location(in: self)
            let next = note(at: point)
            let previous = touchNotes[identifier]
            guard next != previous else { continue }
            if let previous { release(previous); changed.insert(previous) }
            if let next {
                touchNotes[identifier] = next
                press(next, velocity: velocity(for: next, point: point))
                changed.insert(next)
            } else {
                touchNotes.removeValue(forKey: identifier)
            }
        }
        invalidate(changed)
    }

    private func end(_ touches: Set<UITouch>) {
        var changed = Set<Int>()
        for touch in touches {
            let identifier = ObjectIdentifier(touch)
            if let note = touchNotes.removeValue(forKey: identifier) { release(note); changed.insert(note) }
        }
        invalidate(changed)
    }

    private func press(_ note: Int, velocity: Int) {
        let count = noteTouchCounts[note, default: 0]
        noteTouchCounts[note] = count + 1
        if count == 0 { onNote?(note, true, velocity) }
    }

    private func release(_ note: Int) {
        let count = max(0, (noteTouchCounts[note] ?? 0) - 1)
        noteTouchCounts[note] = count
        if count == 0 { onNote?(note, false, 0) }
    }

    private func note(at point: CGPoint) -> Int? {
        guard bounds.contains(point) else { return nil }
        if let match = blackRects.first(where: { $0.value.contains(point) }) { return match.key }
        return whiteRects.first(where: { $0.value.contains(point) })?.key
    }

    private func velocity(for note: Int, point: CGPoint) -> Int {
        let keyRect = blackRects[note] ?? whiteRects[note] ?? bounds
        let ratio = min(1, max(0, (point.y - keyRect.minY) / max(1, keyRect.height)))
        return min(127, max(1, Int((1 + ratio * 126).rounded())))
    }

    private func rebuildKeyRects() {
        let previousWhite = whiteRects, previousBlack = blackRects
        whiteRects.removeAll(keepingCapacity: true)
        blackRects.removeAll(keepingCapacity: true)
        let whiteCount = (firstNote...lastNote).filter { !blackOffsets.contains($0 % 12) }.count
        let whiteWidth = bounds.width / CGFloat(max(1, whiteCount))
        let blackWidth = whiteWidth * 0.62
        let blackHeight = bounds.height * 0.62
        var whiteIndex = 0
        for note in firstNote...lastNote {
            if blackOffsets.contains(note % 12) {
                blackRects[note] = CGRect(
                    x: CGFloat(whiteIndex) * whiteWidth - blackWidth / 2,
                    y: 0,
                    width: blackWidth,
                    height: blackHeight
                )
            } else {
                whiteRects[note] = CGRect(
                    x: CGFloat(whiteIndex) * whiteWidth,
                    y: 0,
                    width: whiteWidth,
                    height: bounds.height
                )
                whiteIndex += 1
            }
        }
        // O SwiftUI refaz o layout a cada atualização da tela: com as teclas no mesmo lugar não há o que redesenhar.
        if whiteRects != previousWhite || blackRects != previousBlack { canvas.setNeedsDisplay() }
    }
}

/// Camada de desenho do teclado: fica por cima do degradê neon e não recebe toques.
private final class BronzeKeyboardCanvas: UIView {
    var painter: ((CGContext) -> Void)?
    override func draw(_ rect: CGRect) {
        guard let context = UIGraphicsGetCurrentContext() else { return }
        painter?(context)
    }
}

/// Rodas Pitch e Mod do teclado, no mesmo roxo neon. Pitch acende do centro para onde a roda foi;
/// Mod enche de baixo para cima.
struct BronzeKeyboardExpressionWheel: View {
    let title: String
    let mark: String
    @Binding var value: Double
    let spring: Bool
    private static let violet = Color(bronzeHex: 0x7c3aff)
    private static let purple = Color(bronzeHex: 0xc04dff)
    private static let pink = Color(bronzeHex: 0xff4fd8)

    var body: some View {
        VStack(spacing: 3) {
            Text(title.uppercased()).font(.bronzeUI(9)).tracking(1.2).foregroundStyle(Color(bronzeHex: 0xd9b8ff))
            GeometryReader { geometry in
                let height = geometry.size.height
                let thumb = min(34.0, height * 0.3)
                let travel = max(1, height - thumb)
                let shape = RoundedRectangle(cornerRadius: 8, style: .continuous)
                ZStack(alignment: .top) {
                    shape.fill(LinearGradient(colors: [Color(bronzeHex: 0x06030c), Color(bronzeHex: 0x1a1030), Color(bronzeHex: 0x06030c)],
                                              startPoint: .leading, endPoint: .trailing))
                    if spring {
                        let delta = (value - 0.5) * height
                        LinearGradient(colors: [Self.pink, Self.purple, Self.violet], startPoint: .top, endPoint: .bottom)
                            .frame(height: abs(delta))
                            .offset(y: delta > 0 ? height / 2 - delta : height / 2)
                            .shadow(color: Self.purple.opacity(0.7), radius: 6)
                            .allowsHitTesting(false)
                        Rectangle().fill(Self.purple.opacity(0.85)).frame(height: 1.5)
                            .offset(y: height / 2 - 0.75).allowsHitTesting(false)
                    } else {
                        LinearGradient(colors: [Self.violet, Self.purple, Self.pink], startPoint: .bottom, endPoint: .top)
                            .frame(height: height * min(1, max(0, value)))
                            .frame(maxHeight: .infinity, alignment: .bottom)
                            .shadow(color: Self.purple.opacity(0.7), radius: 6)
                            .allowsHitTesting(false)
                    }
                    VStack(spacing: 0) {
                        ForEach(0..<12) { _ in Rectangle().fill(.white.opacity(0.07)).frame(height: 1).frame(maxHeight: .infinity) }
                    }.padding(.horizontal, 6).allowsHitTesting(false)
                    RoundedRectangle(cornerRadius: 6, style: .continuous)
                        .fill(LinearGradient(colors: [Color(bronzeHex: 0x3b2a63), Color(bronzeHex: 0x160d29)], startPoint: .top, endPoint: .bottom))
                        .overlay(RoundedRectangle(cornerRadius: 6, style: .continuous).stroke(Color(bronzeHex: 0xd9a6ff).opacity(0.55), lineWidth: 1))
                        .overlay(alignment: .top) {
                            Capsule().fill(Self.purple).frame(height: 2).padding(.horizontal, 7).padding(.top, 3)
                                .shadow(color: Self.purple, radius: 4)
                        }
                        .overlay(Text(mark).font(.bronzeUI(13)).foregroundStyle(Color(bronzeHex: 0xf0d6ff)).shadow(color: Self.purple, radius: 4))
                        .shadow(color: .black.opacity(0.6), radius: 3, y: 2)
                        .padding(.horizontal, 2)
                        .frame(maxWidth: .infinity).frame(height: thumb)
                        .offset(y: (1 - value) * travel)
                }
                .clipShape(shape)
                .overlay(shape.stroke(Self.purple.opacity(0.45), lineWidth: 1).allowsHitTesting(false))
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0).onChanged { gesture in
                    value = min(1, max(0, 1 - (gesture.location.y - thumb / 2) / travel))
                }.onEnded { _ in if spring { value = 0.5 } })
            }
        }.frame(width: 44)
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(spring ? "Pitch bend" : "Modulation")
            .accessibilityIdentifier(spring ? "bronze.keyboard.pitch" : "bronze.keyboard.modulation")
            .accessibilityValue(spring ? String(format: "%.0f%%", (value - 0.5) * 200) : String(Int((value * 127).rounded())))
            .accessibilityAdjustableAction { direction in value = min(1, max(0, value + (direction == .increment ? 0.05 : -0.05))) }
            .accessibilityAction(named: "Zerar") { value = spring ? 0.5 : 0 }
            .onDisappear { if spring { value = 0.5 } }
    }
}

// Measures intrinsically sized editor rows inside a bounded workspace. Most
// pages use the available dimensions directly; this also keeps advanced panels
// usable on the shortest supported landscape displays without vertical scroll.
private struct BronzeEditorHeight: PreferenceKey {
    static let defaultValue: CGFloat = 1
    static func reduce(value: inout CGFloat, nextValue: () -> CGFloat) { value = max(value, nextValue()) }
}
struct BronzeFittedEditor<Content: View>: View {
    @ViewBuilder let content: () -> Content
    @State private var measuredHeight: CGFloat = 1
    var body: some View {
        GeometryReader { geometry in
            let scale = min(1, geometry.size.height / max(1, measuredHeight))
            content().frame(width: geometry.size.width).fixedSize(horizontal: false, vertical: true)
                .background(GeometryReader { size in Color.clear.preference(key: BronzeEditorHeight.self, value: size.size.height) })
                .scaleEffect(scale, anchor: .top)
                .frame(width: geometry.size.width, height: geometry.size.height, alignment: .top)
                .environment(\.bronzeContentSize, geometry.size)
        }.onPreferenceChange(BronzeEditorHeight.self) { measuredHeight = $0 }
    }
}

/// A tela do Bronze Drummer foi desenhada para iPad e Mac. No celular ela é montada num espaço
/// virtual de 560 pt de altura (e a largura que sobrar) e reduzida para caber, sem mudar nenhum comando.
struct BronzeDrummerPhoneFit<Content: View>: View {
    static var virtualHeight: CGFloat { 560 }
    @ViewBuilder let content: () -> Content
    var body: some View {
        GeometryReader { geometry in
            let scale = min(1, geometry.size.height / Self.virtualHeight)
            content()
                .frame(width: geometry.size.width / scale, height: geometry.size.height / scale)
                .scaleEffect(scale, anchor: .topLeading)
                .frame(width: geometry.size.width, height: geometry.size.height, alignment: .topLeading)
        }
    }
}

// A single UIKit recognizer pair owns taps and holds on iOS 15 and later.
// Releasing before the hold threshold fires the tap; a completed hold never taps.
struct BronzeTapHoldSurface: UIViewRepresentable {
    @Environment(\.isEnabled) private var enabled
    let tap: () -> Void
    let hold: () -> Void
    var holdDuration: TimeInterval? = nil
    static var usesSecondaryClick: Bool {
        #if targetEnvironment(macCatalyst)
        return true
        #else
        return ProcessInfo.processInfo.isiOSAppOnMac
        #endif
    }
    func makeCoordinator() -> Coordinator { Coordinator(self) }
    func makeUIView(context: Context) -> UIView {
        let view = UIView()
        let short = UITapGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.tap))
        if Self.usesSecondaryClick {
            short.buttonMaskRequired = .primary
            view.addInteraction(UIContextMenuInteraction(delegate: context.coordinator))
        }
        let long = UILongPressGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.hold(_:)))
        long.minimumPressDuration = holdDuration ?? 0.56
        long.allowableMovement = 10
        if !Self.usesSecondaryClick {
            short.require(toFail: long)
            view.addGestureRecognizer(long)
        }
        view.addGestureRecognizer(short)
        view.isAccessibilityElement = false
        return view
    }
    func updateUIView(_ view: UIView, context: Context) {
        context.coordinator.parent = self
        view.isUserInteractionEnabled = enabled
    }
    final class Coordinator: NSObject, UIContextMenuInteractionDelegate {
        var parent: BronzeTapHoldSurface
        init(_ parent: BronzeTapHoldSurface) { self.parent = parent }
        @objc func tap() { if parent.enabled { parent.tap() } }
        func contextMenuInteraction(_ interaction: UIContextMenuInteraction, configurationForMenuAtLocation location: CGPoint) -> UIContextMenuConfiguration? {
            guard parent.enabled else { return nil }
            // Catalyst routes secondary clicks through contextual interactions,
            // not through UITapGestureRecognizer's button mask.
            DispatchQueue.main.async { [weak self] in self?.parent.hold() }
            return nil
        }
        @objc func hold(_ gesture: UILongPressGestureRecognizer) {
            if parent.enabled && gesture.state == .began { parent.hold() }
        }
    }
}

#if targetEnvironment(macCatalyst)
/// Reserve desktop window space for the sidebar instead of applying the
/// phone/tablet's condensed transport and mixer layout.
struct BronzeMacSidebarWindow: UIViewRepresentable {
    let expanded: Bool
    final class WindowSizingView: UIView {
        var expanded = false { didSet { if oldValue != expanded { applySize() } } }
        override func didMoveToWindow() { super.didMoveToWindow(); applySize() }
        private func applySize() {
            window?.windowScene?.sizeRestrictions?.minimumSize = CGSize(width: expanded ? 1464 : 1024, height: 680)
        }
    }
    func makeUIView(context: Context) -> WindowSizingView {
        let view = WindowSizingView(); view.isUserInteractionEnabled = false; view.expanded = expanded; return view
    }
    func updateUIView(_ view: WindowSizingView, context: Context) { view.expanded = expanded }
}

#if DEBUG
/// Local smoke capture of this app's own window, without screen recording or
/// Accessibility permissions. Only enabled by an explicit test environment.
enum BronzeMacSmoke {
    static let navigate = Notification.Name("BronzeMacSmokeNavigate")
    static func start(window: UIWindow) {
        guard ProcessInfo.processInfo.environment["BRONZE_UI_TEST"] == "1",
              let directory = ProcessInfo.processInfo.environment["BRONZE_MAC_CAPTURE"] else { return }
        Task { @MainActor in
            do {
                try BronzeKeychain.write(Data("local-smoke".utf8), key: "mac-smoke")
                let restored = try BronzeKeychain.read("mac-smoke") == Data("local-smoke".utf8)
                BronzeKeychain.remove("mac-smoke")
                NSLog("[BronzeMacSmoke] keychain=%d", restored)
            } catch { NSLog("[BronzeMacSmoke] keychain error: %@", error.localizedDescription) }
            try? FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
            try? await Task.sleep(nanoseconds: 12_000_000_000)
            for scene in ["home", "sidebar", "home", "pads", "fxEditor", "home", "eq", "settings", "home", "preset", "home", "learn", "home"] {
                NotificationCenter.default.post(name: navigate, object: scene)
                try? await Task.sleep(nanoseconds: 1_500_000_000)
                let image = UIGraphicsImageRenderer(bounds: window.bounds).image { _ in
                    window.drawHierarchy(in: window.bounds, afterScreenUpdates: true)
                }
                try? image.pngData()?.write(to: URL(fileURLWithPath: directory).appendingPathComponent(scene + ".png"))
                NSLog("[BronzeMacSmoke] %@ %.0fx%.0f", scene, window.bounds.width, window.bounds.height)
            }
        }
    }
}
#endif

/// Only secondary mouse events land here. Primary dragging still reaches
/// the underlying knob, fader or button unchanged.
struct BronzeSecondaryClickSurface: UIViewRepresentable {
    @Environment(\.isEnabled) private var enabled
    let action: () -> Void
    final class Surface: UIView {
        override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
            event?.buttonMask.contains(.secondary) == true && super.point(inside: point, with: event)
        }
    }
    final class Coordinator: NSObject {
        var parent: BronzeSecondaryClickSurface
        init(_ parent: BronzeSecondaryClickSurface) { self.parent = parent }
        @objc func click() { if parent.enabled { parent.action() } }
    }
    func makeCoordinator() -> Coordinator { Coordinator(self) }
    func makeUIView(context: Context) -> Surface {
        let view = Surface()
        let click = UITapGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.click))
        click.buttonMaskRequired = .secondary
        view.addGestureRecognizer(click)
        return view
    }
    func updateUIView(_ view: Surface, context: Context) { context.coordinator.parent = self }
}

/// Clique direito em controles que arrastam com qualquer botão (os faders dos módulos): a janela
/// pega o clique direito antes do gesto de arrasto, abre o MIDI Learn direto e não mexe no valor.
@MainActor final class BronzeSecondaryClickRouter {
    static let shared = BronzeSecondaryClickRouter()
    private var targets: [UUID: (frame: CGRect, action: () -> Void)] = [:]
    func register(_ id: UUID, frame: CGRect, action: @escaping () -> Void) { targets[id] = (frame, action) }
    func remove(_ id: UUID) { targets[id] = nil }
    func action(at point: CGPoint) -> (() -> Void)? {
        targets.values.first { $0.frame.contains(point) }?.action
    }
}

/// Área do controle (em coordenadas da janela) que responde ao clique direito pela janela.
struct BronzeSecondaryClickArea: View {
    let action: () -> Void
    @State private var id = UUID()
    var body: some View {
        GeometryReader { geometry in
            Color.clear
                .onAppear { BronzeSecondaryClickRouter.shared.register(id, frame: geometry.frame(in: .global), action: action) }
                .onChange(of: geometry.frame(in: .global)) { frame in
                    BronzeSecondaryClickRouter.shared.register(id, frame: frame, action: action)
                }
                .onDisappear { BronzeSecondaryClickRouter.shared.remove(id) }
        }
        .allowsHitTesting(false)
    }
}

extension UIResponder {
    @objc func bronzeCaptureFirstResponder(_ sender: Any?) { BronzeAppWindow.firstResponder = self }
}

final class BronzeAppWindow: UIWindow {
    private var swallowed = Set<ObjectIdentifier>()
    /// Teclado do computador tocando notas (igual ao Windows): Z…M e Q…P, velocity 110.
    static var noteHandler: ((Int, Bool) -> Void)?
    fileprivate static weak var firstResponder: UIResponder?
    private static let keyNotes: [UIKeyboardHIDUsage: Int] = [
        .keyboardZ: 48, .keyboardS: 49, .keyboardX: 50, .keyboardD: 51, .keyboardC: 52, .keyboardV: 53,
        .keyboardG: 54, .keyboardB: 55, .keyboardH: 56, .keyboardN: 57, .keyboardJ: 58, .keyboardM: 59,
        .keyboardQ: 60, .keyboard2: 61, .keyboardW: 62, .keyboard3: 63, .keyboardE: 64, .keyboardR: 65,
        .keyboard5: 66, .keyboardT: 67, .keyboard6: 68, .keyboardY: 69, .keyboard7: 70, .keyboardU: 71,
        .keyboardI: 72, .keyboard9: 73, .keyboardO: 74, .keyboard0: 75, .keyboardP: 76,
    ]
    private var heldKeys: [UIKeyboardHIDUsage: Int] = [:]
    private var deactivateObserver: NSObjectProtocol?

    override init(windowScene: UIWindowScene) {
        super.init(windowScene: windowScene)
        // Janela perdeu o foco com tecla presa: solta as notas.
        deactivateObserver = NotificationCenter.default.addObserver(forName: UIScene.willDeactivateNotification,
            object: windowScene, queue: .main) { [weak self] _ in MainActor.assumeIsolated { self?.releaseKeys() } }
    }
    required init?(coder: NSCoder) { super.init(coder: coder) }

    private func releaseKeys() {
        for note in heldKeys.values { Self.noteHandler?(note, false) }
        heldKeys.removeAll()
    }

    /// Digitando num campo de texto, as teclas não tocam.
    private var typing: Bool {
        #if BRONZE_AUDIO_UNIT
        // No AU a janela é da DAW e UIApplication.shared não existe em extensão.
        return false
        #else
        Self.firstResponder = nil
        UIApplication.shared.sendAction(#selector(UIResponder.bronzeCaptureFirstResponder(_:)), to: nil, from: nil, for: nil)
        return Self.firstResponder is UITextInput
        #endif
    }

    private func handlePresses(_ event: UIPressesEvent) {
        for press in event.allPresses {
            guard let key = press.key else { continue }
            switch press.phase {
            case .began:
                guard heldKeys[key.keyCode] == nil, let note = Self.keyNotes[key.keyCode],
                      key.modifierFlags.intersection([.command, .control, .alternate]).isEmpty, !typing else { continue }
                heldKeys[key.keyCode] = note
                Self.noteHandler?(note, true)
            case .ended, .cancelled:
                if let note = heldKeys.removeValue(forKey: key.keyCode) { Self.noteHandler?(note, false) }
            default: break
            }
        }
    }

    override func sendEvent(_ event: UIEvent) {
        if let presses = event as? UIPressesEvent { handlePresses(presses) }
        if event.type == .touches, let touches = event.allTouches, !touches.isEmpty {
            // Só na tela principal: com uma janela por cima (Settings, Learn...) o clique segue normal.
            if event.buttonMask.contains(.secondary), rootViewController?.presentedViewController == nil {
                for touch in touches where touch.phase == .began {
                    if let action = BronzeSecondaryClickRouter.shared.action(at: touch.location(in: nil)) {
                        swallowed.insert(ObjectIdentifier(touch))
                        action()
                    }
                }
            }
            if !swallowed.isEmpty, touches.allSatisfy({ swallowed.contains(ObjectIdentifier($0)) }) {
                for touch in touches where touch.phase == .ended || touch.phase == .cancelled {
                    swallowed.remove(ObjectIdentifier(touch))
                }
                return
            }
        }
        super.sendEvent(event)
    }
}
#endif

extension View {
    func bronzeTapHold(duration: TimeInterval? = nil, tap: @escaping () -> Void, hold: @escaping () -> Void) -> some View {
        self.allowsHitTesting(false)
            .overlay(BronzeTapHoldSurface(tap: tap, hold: hold, holdDuration: duration).accessibilityHidden(true))
            .accessibilityElement(children: .combine)
            .accessibilityAction { tap() }
    }
}

// Keep the menu instance stable while meters publish updates. Replacing an open
// menu resets its scroll offset on older iOS releases.
struct BronzeStableMenu: UIViewRepresentable {
    @Environment(\.bronzeConfigurationBorders) private var inConfiguration
    @Environment(\.isEnabled) private var enabled
    let title: String
    let choices: [String]
    let selected: Int
    let select: (Int) -> Void
    func makeCoordinator() -> Coordinator { Coordinator() }
    func makeUIView(context: Context) -> UIButton {
        let button = UIButton(type: .system)
        button.showsMenuAsPrimaryAction = true
        button.backgroundColor = UIColor(white: 0.17, alpha: 1)
        button.layer.cornerRadius = 6
        button.titleLabel?.font = UIFont(name: "JetBrainsMono-ExtraBold", size: 12) ?? .boldSystemFont(ofSize: 12)
        button.titleLabel?.adjustsFontSizeToFitWidth = true
        button.tintColor = .white
        return button
    }
    func updateUIView(_ view: UIButton, context: Context) {
        let coordinator = context.coordinator
        coordinator.select = select
        view.isEnabled = enabled
        view.backgroundColor = inConfiguration ? UIColor(BronzeTheme.configurationField) : UIColor(white: 0.17, alpha: 1)
        if view.title(for: .normal) != title { view.setTitle(title, for: .normal) }
        guard coordinator.choices != choices || coordinator.selected != selected else { return }
        coordinator.choices = choices; coordinator.selected = selected
        let snapshot = choices
        view.menu = UIMenu(children: choices.enumerated().map { index, label in
            UIAction(title: label, state: index == selected ? .on : .off) { [weak coordinator] _ in
                guard let coordinator, coordinator.choices == snapshot else { return }
                coordinator.select(index)
            }
        })
    }
    final class Coordinator {
        var choices: [String] = []
        var selected = -2
        var select: (Int) -> Void = { _ in }
    }
}

// UIKit presents a transparent floating panel on iOS 15/16 as well as newer
// systems; SwiftUI's compact popover adaptation would turn it into a sheet.
// Botão liga/desliga opcional no painel do knob (ex.: Limiter do Gain).
struct BronzeKnobToggle {
    let title: String
    let isOn: Bool
    let set: (Bool) -> Void
}

struct BronzeKnobFocusPresenter: UIViewRepresentable {
    @Binding var isPresented: Bool
    @Binding var value: Double
    let label: String
    var displayValue: String?
    var definition: BronzeProcessorParameter?
    let step: Double
    let tint: Color
    var toggle: BronzeKnobToggle? = nil
    func makeCoordinator() -> Coordinator { Coordinator(self) }
    func makeUIView(context: Context) -> UIView {
        let view = UIView(); view.isUserInteractionEnabled = false
        return view
    }
    func updateUIView(_ view: UIView, context: Context) {
        let coordinator = context.coordinator
        coordinator.parent = self
        guard isPresented || coordinator.isVisible else { return }
        // Presentation and dismissal must happen after SwiftUI's update pass.
        DispatchQueue.main.async { [weak view, weak coordinator] in
            guard let view, let coordinator else { return }
            coordinator.state.synchronize(coordinator.parent)
            if coordinator.parent.isPresented { coordinator.show(from: view) }
            else { coordinator.hide() }
        }
    }
    static func dismantleUIView(_ view: UIView, coordinator: Coordinator) { coordinator.hide() }

    final class Coordinator {
        var parent: BronzeKnobFocusPresenter
        let state = BronzeKnobFocusState()
        private var controller: BronzeKnobFocusController?
        var isVisible: Bool { controller != nil }
        init(_ parent: BronzeKnobFocusPresenter) {
            self.parent = parent
            state.write = { [weak self] value in self?.parent.value = value }
            state.close = { [weak self] in
                self?.parent.isPresented = false
                self?.hide()
            }
        }
        func show(from source: UIView) {
            guard controller == nil, source.window != nil else { return }
            var responder: UIResponder? = source
            while responder != nil && !(responder is UIViewController) { responder = responder?.next }
            guard var presenter = responder as? UIViewController else { return }
            while let presented = presenter.presentedViewController { presenter = presented }
            guard !presenter.isBeingDismissed, !presenter.isBeingPresented else { return }
            let next = BronzeKnobFocusController(rootView: BronzeKnobFocusPanel(state: state))
            next.orientationMask = presenter.supportedInterfaceOrientations
            next.modalPresentationStyle = .overFullScreen
            next.modalTransitionStyle = .crossDissolve
            next.view.backgroundColor = .clear
            controller = next
            presenter.present(next, animated: false)
        }
        func hide() {
            guard let controller else { return }
            self.controller = nil
            controller.dismiss(animated: false)
        }
    }
}

final class BronzeKnobFocusController: UIHostingController<BronzeKnobFocusPanel> {
    var orientationMask: UIInterfaceOrientationMask = .landscape
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { orientationMask }
    override var prefersStatusBarHidden: Bool { true }
}

final class BronzeKnobFocusState: ObservableObject {
    @Published var value = 0.0
    @Published var text = ""
    var label = ""
    var tint = Color.bronzeLight
    var definition: BronzeProcessorParameter?
    var step = 0.01
    var write: (Double) -> Void = { _ in }
    var close: () -> Void = {}
    /// Texto próprio do valor (ex.: Hz do Filter dos pads) quando não há `definition`.
    var format: ((Double) -> String)?
    @Published var toggleTitle: String?
    @Published var toggleOn = false
    var setToggle: (Bool) -> Void = { _ in }
    func synchronize(_ source: BronzeKnobFocusPresenter) {
        label = source.label; tint = source.tint; definition = source.definition; step = source.step
        if toggleTitle != source.toggle?.title { toggleTitle = source.toggle?.title }
        if let toggle = source.toggle {
            if toggleOn != toggle.isOn { toggleOn = toggle.isOn }
            setToggle = toggle.set
        }
        if value != source.value { value = source.value }
        let next = source.displayValue ?? definition.map { $0.text($0.value(value)) } ?? "\(Int((value * 100).rounded()))%"
        if text != next { text = next }
    }
    func setValue(_ next: Double) {
        guard next.isFinite else { return }
        value = min(1, max(0, next))
        if let format { text = format(value) }
        else if let definition { text = definition.text(definition.value(value)) }
        write(value)
    }
    func adjust(_ direction: Int) {
        if let definition {
            setValue(definition.normalized(definition.stepped(definition.value(value), direction: direction)))
        } else {
            setValue(value + step * Double(direction))
        }
    }
}

struct BronzeKnobFocusPanel: View {
    @ObservedObject var state: BronzeKnobFocusState
    @State private var idle: Task<Void, Never>?
    /// Fader/± em uso: a tela por trás é avisada só algumas vezes por segundo (o cartão tem valor próprio).
    @State private var interacting = false
    var body: some View {
        ZStack {
            Color.black.opacity(0.001).ignoresSafeArea().onTapGesture { state.close() }
            BronzeKnobFocusCard(state: state, editing: editing).padding(12)
        }.preferredColorScheme(.dark)
            .onAppear { editing(false) }
            .onDisappear { idle?.cancel(); if interacting { interacting = false; BronzeInteraction.end() } }
    }
    private func editing(_ active: Bool) {
        if active != interacting {
            interacting = active
            if active { BronzeInteraction.begin() } else { BronzeInteraction.end() }
        }
        idle?.cancel(); idle = nil
        guard !active else { return }
        idle = Task { @MainActor in
            do { try await Task.sleep(nanoseconds: 2_000_000_000) } catch { return }
            guard !Task.isCancelled else { return }
            state.close()
        }
    }
}

/// O cartão do modal flutuante do knob: nome, +/−, knob grande, fader e valor.
struct BronzeKnobFocusCard: View {
    @ObservedObject var state: BronzeKnobFocusState
    var editing: (Bool) -> Void = { _ in }
    @State private var slidingFrom: Double?
    @GestureState private var sliding = false
    var body: some View {
        VStack(spacing: 12) {
            Text(state.label).font(.bronzeUI(18)).foregroundStyle(.white).lineLimit(2)
            HStack(spacing: 14) {
                VStack(spacing: 10) {
                    stepButton("+", direction: 1)
                    stepButton("−", direction: -1)
                }
                BronzeDialFace(value: state.value, tint: state.tint).frame(width: 118, height: 118).accessibilityHidden(true)
                ZStack(alignment: .top) {
                    RoundedRectangle(cornerRadius: 3).fill(Color(bronzeHex: 0x0b0c10)).frame(width: 8)
                        .overlay(RoundedRectangle(cornerRadius: 3).stroke(Color.gray.opacity(0.6)))
                    RoundedRectangle(cornerRadius: 3)
                        .fill(LinearGradient(colors: [Color(bronzeHex: 0x444b55), .black, Color(bronzeHex: 0x353b44)], startPoint: .top, endPoint: .bottom))
                        .overlay(RoundedRectangle(cornerRadius: 3).stroke(Color.gray))
                        .shadow(color: state.tint.opacity(0.45), radius: 5)
                        .frame(width: 30, height: 20).offset(y: (1 - state.value) * 98)
                }.frame(width: 34, height: 118).contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 0).updating($sliding) { _, active, _ in active = true }.onChanged { gesture in
                        if slidingFrom == nil { slidingFrom = state.value; editing(true) }
                        // Relative movement: touching the track never jumps the value.
                        state.setValue((slidingFrom ?? state.value) - gesture.translation.height / 98)
                    }.onEnded { _ in slidingFrom = nil; editing(false) })
                    .onChange(of: sliding) { active in if !active { slidingFrom = nil; editing(false) } }
                    .accessibilityElement().accessibilityLabel("Ajustar \(state.label)").accessibilityValue(state.text)
                    .accessibilityAdjustableAction { direction in state.adjust(direction == .increment ? 1 : -1); editing(false) }
                    .accessibilityIdentifier("bronze.knob.slider")
            }
            Text(state.text).font(.bronzeUI(16)).foregroundStyle(state.tint).monospacedDigit()
                .accessibilityIdentifier("bronze.knob.value")
            if let title = state.toggleTitle {
                Button(title) {
                    state.toggleOn.toggle()
                    state.setToggle(state.toggleOn)
                    editing(false)
                }
                .buttonStyle(BronzeDeckButtonStyle(palette: state.toggleOn ? .purple : .grey, selected: state.toggleOn, size: 12))
                .frame(width: 170, height: 34)
                .accessibilityAddTraits(state.toggleOn ? .isSelected : [])
                .accessibilityIdentifier("bronze.knob.toggle")
            }
        }.padding(.horizontal, 28).padding(.top, 22).padding(.bottom, 18)
            .background(Color(bronzeHex: 0x0d0c10).opacity(0.96))
            .clipShape(RoundedRectangle(cornerRadius: 22))
            .overlay(RoundedRectangle(cornerRadius: 22).stroke(state.tint.opacity(0.8), lineWidth: 1.5))
            .shadow(color: .black.opacity(0.7), radius: 25, y: 16)
            .shadow(color: state.tint.opacity(0.22), radius: 15)
            .accessibilityIdentifier("bronze.knob.focus")
    }
    private func stepButton(_ label: String, direction: Int) -> some View {
        BronzeKnobStepButton(label: label, tint: state.tint, editing: editing) { state.adjust(direction) }
            .accessibilityLabel("\(direction > 0 ? "Aumentar" : "Diminuir") \(state.label)")
    }
}

private struct BronzeKnobStepButton: View {
    let label: String
    let tint: Color
    let editing: (Bool) -> Void
    let action: () -> Void
    @State private var repeating: Task<Void, Never>?
    @State private var pressed = false
    @GestureState private var touching = false
    var body: some View {
        Text(label).font(.bronzeUI(22)).foregroundStyle(.white).frame(width: 34, height: 46)
            .background(LinearGradient(colors: [Color(bronzeHex: 0x343943), Color(bronzeHex: 0x121419)], startPoint: .top, endPoint: .bottom))
            .clipShape(BronzeTheme.buttonShape)
            .overlay(BronzeTheme.buttonShape.stroke(tint.opacity(0.7)))
            .brightness(pressed ? 0.2 : 0).contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).updating($touching) { _, active, _ in active = true }.onChanged { _ in
                guard !pressed else { return }
                pressed = true; editing(true); action()
                repeating = Task { @MainActor in
                    do {
                        try await Task.sleep(nanoseconds: 280_000_000)
                        while !Task.isCancelled {
                            action()
                            try await Task.sleep(nanoseconds: 60_000_000)
                        }
                    } catch {}
                }
            }.onEnded { _ in stop(); editing(false) })
            .onChange(of: touching) { active in if !active { stop(); editing(false) } }
            .onDisappear { stop() }
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { action(); editing(false) }
    }
    private func stop() { repeating?.cancel(); repeating = nil; pressed = false }
}

struct BronzeTransparentModalBackground: UIViewRepresentable {
    func makeUIView(context: Context) -> UIView { ClearView() }
    func updateUIView(_ view: UIView, context: Context) {}
    private final class ClearView: UIView {
        override func didMoveToWindow() {
            super.didMoveToWindow()
            DispatchQueue.main.async { [weak self] in
                var responder: UIResponder? = self
                while let current = responder {
                    if let controller = current as? UIViewController {
                        controller.view.backgroundColor = .clear
                        break
                    }
                    responder = current.next
                }
            }
        }
    }
}



// The held note and the second finger have separate identities. Capturing both at
// the graph level also lets a second finger start between two band handles.
struct BronzeEQGraphInput: UIViewRepresentable {
    let centers: [CGPoint]
    let select: (Int) -> Void
    let position: (Int, CGPoint) -> Void
    let quality: (Int, CGFloat) -> Void

    func makeUIView(context: Context) -> InputView { InputView() }
    func updateUIView(_ view: InputView, context: Context) { view.graph = self }

    final class InputView: UIView, UIGestureRecognizerDelegate {
        var graph: BronzeEQGraphInput?
        /// Bolinha presa: o gráfico se redesenha sozinho e a tela só é avisada ao soltar.
        private var held: UITouch? {
            didSet {
                if held != nil, oldValue == nil { BronzeInteraction.begin() }
                if held == nil, oldValue != nil { BronzeInteraction.end() }
            }
        }
        private var modifier: UITouch?
        private var band: Int?
        private var grabOffset = CGPoint.zero
        private var lastModifierY: CGFloat = 0
        private var adjustingQ = false

        init() {
            super.init(frame: .zero)
            isMultipleTouchEnabled = true
            backgroundColor = .clear
            let scroll = UIPanGestureRecognizer(target: self, action: #selector(scrolled(_:)))
            scroll.allowedTouchTypes = []
            scroll.allowedScrollTypesMask = .all
            scroll.cancelsTouchesInView = false
            scroll.delaysTouchesBegan = false
            scroll.delegate = self
            addGestureRecognizer(scroll)
        }
        required init?(coder: NSCoder) { nil }

        override func willMove(toWindow window: UIWindow?) {
            super.willMove(toWindow: window)
            if window == nil { held = nil; modifier = nil; band = nil; adjustingQ = false }
        }

        private func hitBand(_ point: CGPoint) -> Int? {
            guard let centers = graph?.centers else { return nil }
            var best: Int?
            var distance: CGFloat = 22 * 22
            for (index, center) in centers.enumerated() {
                let dx = point.x - center.x, dy = point.y - center.y
                let d = dx * dx + dy * dy
                if d <= distance { best = index; distance = d }
            }
            return best
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            if held == nil, let graph {
                for touch in touches.sorted(by: { $0.timestamp < $1.timestamp }) {
                    let point = touch.location(in: self)
                    guard let index = hitBand(point) else { continue }
                    held = touch
                    band = index
                    grabOffset = CGPoint(x: graph.centers[index].x - point.x, y: graph.centers[index].y - point.y)
                    graph.select(index)
                    break
                }
            }
            if held != nil, modifier == nil,
               let touch = touches.first(where: { $0 !== held && $0.type == .direct }) {
                modifier = touch
                lastModifierY = touch.location(in: self).y
                adjustingQ = true
            }
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let band else { return }
            if let modifier, touches.contains(modifier) {
                let y = modifier.location(in: self).y
                graph?.quality(band, lastModifierY - y)
                lastModifierY = y
            } else if !adjustingQ, let held, touches.contains(held) {
                let point = held.location(in: self)
                graph?.position(band, CGPoint(x: point.x + grabOffset.x, y: point.y + grabOffset.y))
            }
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }
        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }
        private func release(_ touches: Set<UITouch>) {
            if let held, touches.contains(held) {
                self.held = nil
                modifier = nil
                band = nil
                adjustingQ = false
            } else if let modifier, touches.contains(modifier) {
                self.modifier = nil
            }
        }

        override func gestureRecognizerShouldBegin(_ gestureRecognizer: UIGestureRecognizer) -> Bool { held != nil }
        func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer,
                               shouldRecognizeSimultaneouslyWith other: UIGestureRecognizer) -> Bool { true }
        @objc private func scrolled(_ sender: UIPanGestureRecognizer) {
            guard let band, held != nil, sender.state == .began || sender.state == .changed else { return }
            adjustingQ = true
            let delta = sender.translation(in: self).y
            sender.setTranslation(.zero, in: self)
            if delta != 0 { graph?.quality(band, -delta) }
        }
    }
}

// MARK: - Cores escolhidas no Config (Background e Fader)

/// Cor do fundo da interface e da alça dos faders, escolhidas em Config.
@MainActor
final class BronzeAppearance: ObservableObject {
    static let shared = BronzeAppearance()
    // iPhone e celular: sem a opção Background; o fundo segue Background Módulos.
    static let defaultBackground: UInt32 = 0x000000
    // Padrões escolhidos pelo usuário em 2026-12-24 (as cores que ele usava no iPad).
    static let defaultFader: UInt32 = 0x61187C
    static let defaultModules: UInt32 = 0x0A0C11
    static let moduleChoices: [UInt32] = [0x131722, 0x000000, 0x0A0C11, 0x1B2233, 0x2C0977,
                                          0x1E3328, 0x2B3142, 0x3A3F4A, 0x5A606B, 0x8E939C]
    static let backgroundChoices: [UInt32] = [0x1B2233, 0x2C0977, 0x0A0C11, 0x000000, 0x1E3328,
                                              0x3A3F4A, 0x5A606B, 0x8E939C, 0xB4B8BF, 0xD9DCE1]
    static let faderChoices: [UInt32] = [0xC6C6C6, 0xFFFFFF, 0x8E939C, 0x3A3A3B, 0x111111,
                                         0xFFBA45, 0xFF6A00, 0x23B26D, 0x3B6FE0, 0xF0544C]

    @Published var background: UInt32 { didSet { UserDefaults.standard.set(Int(background), forKey: "bronze.appearance.background") } }
    @Published var fader: UInt32 { didSet { UserDefaults.standard.set(Int(fader), forKey: "bronze.appearance.fader") } }
    @Published var modules: UInt32 { didSet { UserDefaults.standard.set(Int(modules), forKey: "bronze.appearance.modules") } }
    /// View do Config: quais botões aparecem nos módulos.
    @Published var moduleView: BronzeModuleView {
        didSet { if let data = try? JSONEncoder().encode(moduleView) { UserDefaults.standard.set(data, forKey: BronzeModuleView.storageKey) } }
    }
    /// iPhone e celular: o fundo da tela usa a mesma cor dos módulos.
    var screenBackground: UInt32 { BronzePlayerLayout.tenModules ? background : modules }

    private init() {
        let defaults = UserDefaults.standard
        background = !BronzePlayerLayout.tenModules || defaults.object(forKey: "bronze.appearance.background") == nil ? Self.defaultBackground
            : UInt32(truncatingIfNeeded: defaults.integer(forKey: "bronze.appearance.background"))
        modules = defaults.object(forKey: "bronze.appearance.modules") == nil ? Self.defaultModules
            : UInt32(truncatingIfNeeded: defaults.integer(forKey: "bronze.appearance.modules"))
        fader = defaults.object(forKey: "bronze.appearance.fader") == nil ? Self.defaultFader
            : UInt32(truncatingIfNeeded: defaults.integer(forKey: "bronze.appearance.fader"))
        moduleView = BronzeModuleView.stored
    }

    /// Mistura a cor com branco (amount > 0) ou preto (amount < 0).
    static func shade(_ hex: UInt32, _ amount: Double) -> Color {
        let target: Double = amount > 0 ? 255 : 0, t = abs(amount)
        func mix(_ shift: UInt32) -> Double { let c = Double((hex >> shift) & 0xFF); return (c + (target - c) * t) / 255 }
        return Color(red: mix(16), green: mix(8), blue: mix(0))
    }
}

extension Color {
    /// Cor como 0xRRGGBB (para guardar a escolha do seletor livre).
    var bronzeHex: UInt32 {
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        UIColor(self).getRed(&r, green: &g, blue: &b, alpha: &a)
        func byte(_ v: CGFloat) -> UInt32 { UInt32(max(0, min(255, (v * 255).rounded()))) }
        return byte(r) << 16 | byte(g) << 8 | byte(b)
    }
}

/// Fundo da tela do player com a cor escolhida em Config › Background.
struct BronzeAppearanceBackground: View {
    @ObservedObject private var appearance = BronzeAppearance.shared
    var body: some View { BronzeScreenBackground(color: Color(bronzeHex: appearance.screenBackground)) }
}

/// View do Config: Key Range (A-1/C7), Octave (OCT+/OCT-), HLD e MOD aparecem ou não nos módulos.
/// Vai no backup como `moduleView` (mesmo formato do web).
struct BronzeModuleView: Codable, Equatable, Sendable {
    var keyRange = true
    var octave = true
    var hold = true
    var modulation = true

    init() {}
    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        keyRange = try values.decodeIfPresent(Bool.self, forKey: .keyRange) ?? true
        octave = try values.decodeIfPresent(Bool.self, forKey: .octave) ?? true
        hold = try values.decodeIfPresent(Bool.self, forKey: .hold) ?? true
        modulation = try values.decodeIfPresent(Bool.self, forKey: .modulation) ?? true
    }
    var backup: [String: Bool] { ["keyRange": keyRange, "octave": octave, "hold": hold, "modulation": modulation] }
    static let storageKey = "bronze.appearance.moduleView"
    /// O que está salvo (lido de qualquer thread, para o backup).
    static var stored: BronzeModuleView {
        UserDefaults.standard.data(forKey: storageKey).flatMap { try? JSONDecoder().decode(BronzeModuleView.self, from: $0) } ?? BronzeModuleView()
    }
    init(backup: [String: Any]) {
        keyRange = backup["keyRange"] as? Bool ?? true
        octave = backup["octave"] as? Bool ?? true
        hold = backup["hold"] as? Bool ?? true
        modulation = backup["modulation"] as? Bool ?? true
    }
}

struct BronzeModuleViewDialog: View {
    @ObservedObject private var appearance = BronzeAppearance.shared

    var body: some View {
        BronzeNativeModal(title: "View") {
            VStack(spacing: 12) {
                Text("Botões que aparecem nos módulos.").font(.bronzeUI(13)).foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity, alignment: .leading)
                option("Key Range", detail: "A-1 e C7 de todos os módulos", value: $appearance.moduleView.keyRange)
                option("Octave", detail: "OCT + e OCT -", value: $appearance.moduleView.octave)
                option("HLD", detail: "Pedal de sustain", value: $appearance.moduleView.hold)
                option("MOD", detail: "Modulation (CC 1)", value: $appearance.moduleView.modulation)
            }
        }
    }

    private func option(_ title: String, detail: String, value: Binding<Bool>) -> some View {
        Toggle(isOn: value) {
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.bronzeUI(15)).foregroundStyle(Color.bronzeLight)
                Text(detail).font(.bronzeUI(12)).foregroundStyle(.secondary)
            }
        }
        .tint(Color(bronzeHex: 0x23B26D))
        .padding(.horizontal, 14).frame(height: 58)
        .background(RoundedRectangle(cornerRadius: 9).fill(Color.white.opacity(0.06)))
        .accessibilityIdentifier("bronze.view.\(title)")
    }
}

/// Modal de Config para escolher uma cor: cores prontas, seletor livre e Padrão.
struct BronzeColorChoiceDialog: View {
    let title: String
    let detail: String
    let choices: [UInt32]
    let defaultHex: UInt32
    @Binding var hex: UInt32

    var body: some View {
        BronzeNativeModal(title: title) {
            VStack(spacing: 14) {
                Text(detail).font(.bronzeUI(13)).foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .leading)
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 10), count: 5), spacing: 10) {
                    ForEach(choices, id: \.self) { choice in
                        Button { hex = choice } label: {
                            RoundedRectangle(cornerRadius: 9, style: .continuous).fill(Color(bronzeHex: choice)).frame(height: 54)
                                .overlay(RoundedRectangle(cornerRadius: 9, style: .continuous)
                                    .strokeBorder(hex == choice ? Color.white : Color.white.opacity(0.22), lineWidth: hex == choice ? 3 : 1))
                        }.buttonStyle(.plain).accessibilityLabel(String(format: "Cor #%06X", choice))
                    }
                }
                HStack(spacing: 10) {
                    ColorPicker("Outra cor", selection: Binding(get: { Color(bronzeHex: hex) }, set: { hex = $0.bronzeHex }), supportsOpacity: false)
                        .font(.bronzeUI(14)).foregroundStyle(Color.bronzeLight)
                    Button("Padrão") { hex = defaultHex }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 110, height: 40)
                }
            }.frame(maxWidth: 640)
        }
    }
}
