import SwiftUI
import AVFoundation

struct BronzeOscillatorWaveform: View {
    let shape: Int
    var body: some View {
        Canvas { context, size in
            var path = Path()
            for step in 0...200 {
                let x = Double(step) / 200
                let phase = (x * 2).truncatingRemainder(dividingBy: 1)
                let y: Double
                switch shape {
                case 1: y = phase * 2 - 1
                case 2: y = phase < 0.5 ? 1 : -1
                case 3: y = 1 - 4 * abs(phase - 0.5)
                default: y = sin(x * 4 * .pi)
                }
                let point = CGPoint(x: x * size.width, y: (0.5 - y * 0.4) * size.height)
                if step == 0 { path.move(to: point) } else { path.addLine(to: point) }
            }
            context.stroke(path, with: .color(.bronzeLight), lineWidth: 2)
        }.background(.black).clipShape(RoundedRectangle(cornerRadius: 4)).accessibilityHidden(true)
    }
}

struct BronzeNativeOrganEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.bronzeContentSize) private var size
    /// UPPER / LOWER do console: só troca quais drawbars aparecem (os do manual de cima ou os do de baixo).
    @State private var editingLower = false
    @State private var mappingKeyboard = false
    private var compact: Bool { size.height < 480 }
    private var pad: CGFloat { compact ? 6 : 10 }
    private var gap: CGFloat { compact ? 6 : 10 }
    /// Os dois manuais (superior e inferior) e a foto do órgão: só iPad e Mac; no celular não cabem.
    private var showsManuals: Bool { BronzePlayerLayout.runsOnIPad || BronzePlayerLayout.desktopLook }
    private var rotaryHeight: CGFloat { compact ? 84 : min(150, max(112, size.height * 0.19)) }
    private var manualsHeight: CGFloat { showsManuals ? max(220, (size.height - pad * 2) * 0.42) : 0 }
    /// O editor fica dentro de um BronzeFittedEditor (altura fixa): o console dos drawbars ocupa o que sobra.
    private var consoleHeight: CGFloat {
        max(compact ? 120 : 170, size.height - rotaryHeight - gap - pad * 2 - (showsManuals ? manualsHeight + gap : 0))
    }
    private var rotary: BronzeOrganRotary { model.organRotary }
    private static let speedNames = ["Brake", "Slow", "Fast"]
    private static let speedColors: [UInt32] = [0xff5a5a, 0xffd25a, 0xff8a3c]
    private var targetHz: Double { rotary.speed == 2 ? rotary.fastHz : rotary.speed == 1 ? rotary.slowHz : 0 }

    /// Foto do órgão à direita do Rotary e dos Drawbars (quadrada, da altura dos dois).
    private var photoSide: CGFloat { showsManuals ? rotaryHeight + gap + consoleHeight : 0 }
    private var controlsWidth: CGFloat { max(1, size.width - pad * 2 - (showsManuals ? photoSide + gap : 0)) }

    /// iPad de 1024 a 1080 pt: com a foto do lado, o cabeçalho dos drawbars no tamanho cheio (~660 pt) não
    /// cabe e empurrava a tela toda para fora das duas laterais.
    private var tightHeader: Bool { showsManuals && controlsWidth < 690 }

    var body: some View {
        VStack(spacing: gap) {
            HStack(spacing: gap) {
                VStack(spacing: gap) {
                    HStack(spacing: gap) {
                        lesliePanel.frame(width: min(compact ? 250 : 340, controlsWidth * (showsManuals ? 0.4 : 0.36)))
                        rotaryKnob("Slow", definition: .init("Slow", 0.2, 2, 1.12, .hertz), key: \.slowHz, tint: Color(bronzeHex: 0xffd25a))
                        rotaryKnob("Fast", definition: .init("Fast", 2, 10, 10, .hertz), key: \.fastHz, tint: Color(bronzeHex: 0xff8a3c))
                        rotaryKnob("Acceleration", definition: .init("Acceleration", 100, 10000, 1200, .milliseconds), key: \.rampSeconds, tint: Color(bronzeHex: 0xb18cff), multiplier: 1000)
                        rotaryKnob("Depth", definition: .init("Depth", 0, 1, 1, .percent), key: \.depth, tint: Color(bronzeHex: 0x5ee8c0))
                    }.frame(height: rotaryHeight)
                    drawbarConsole.frame(height: consoleHeight)
                }
                if showsManuals { organPhoto.frame(width: photoSide, height: photoSide) }
            }
            if showsManuals { manuals.frame(height: manualsHeight) }
        }
        .padding(pad)
        .background(LinearGradient(colors: [Color(bronzeHex: 0x171b24), Color(bronzeHex: 0x090b10)], startPoint: .top, endPoint: .bottom))
        .clipShape(RoundedRectangle(cornerRadius: 18))
        .overlay(RoundedRectangle(cornerRadius: 18).stroke(Color.white.opacity(0.06), lineWidth: 1))
        .frame(maxWidth: .infinity)
    }

    // MARK: Rotary (Leslie)

    private var lesliePanel: some View {
        let accent = Color(bronzeHex: Self.speedColors[rotary.speed])
        return VStack(alignment: .leading, spacing: compact ? 4 : 8) {
            HStack(spacing: 6) {
                Circle().fill(accent).frame(width: 6, height: 6).shadow(color: accent, radius: 4)
                Text("ROTARY").font(.bronzeUI(compact ? 9 : 11)).tracking(1.6).foregroundStyle(.white.opacity(0.65))
                Spacer(minLength: 4)
                cabinetButton
            }
            HStack(spacing: compact ? 6 : 10) {
                if !compact {
                    BronzeLeslieRotor(hz: targetHz, ramp: rotary.rampSeconds, tint: accent, cabinet: model.organCabinetEnabled)
                        .aspectRatio(1, contentMode: .fit)
                }
                HStack(spacing: compact ? 4 : 6) {
                    ForEach(0..<3, id: \.self) { speed in speedButton(speed) }
                }
            }.frame(maxHeight: .infinity)
        }
        .padding(compact ? 6 : 10)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .modifier(BronzeEncoderTile())
    }

    private var cabinetButton: some View {
        let on = model.organCabinetEnabled
        let green = Color(bronzeHex: 0x6de23a)
        return Button { model.toggleOrganCabinet() } label: {
            HStack(spacing: 5) {
                Circle().fill(on ? green : Color.white.opacity(0.18)).frame(width: 6, height: 6)
                    .shadow(color: on ? green : .clear, radius: 4)
                Text("Gabinet").font(.bronzeUI(compact ? 9 : 11)).foregroundStyle(on ? .white : .white.opacity(0.55))
            }
            .padding(.horizontal, compact ? 7 : 10).frame(height: compact ? 20 : 26)
            .background(Capsule().fill(on ? green.opacity(0.18) : Color.white.opacity(0.05)))
            .overlay(Capsule().stroke(on ? green.opacity(0.6) : Color.white.opacity(0.1), lineWidth: 1))
            .contentShape(Capsule())
        }.buttonStyle(.plain)
            .accessibilityLabel("Gabinet").accessibilityValue(on ? "Ligado" : "Desligado")
    }

    private func speedButton(_ speed: Int) -> some View {
        let selected = rotary.speed == speed
        let color = Color(bronzeHex: Self.speedColors[speed])
        return Button { var next = rotary; next.speed = speed; model.setOrganRotary(next) } label: {
            VStack(spacing: compact ? 3 : 6) {
                Capsule().fill(selected ? color : Color.white.opacity(0.12))
                    .frame(width: compact ? 14 : 22, height: 3)
                    .shadow(color: selected ? color : .clear, radius: 5)
                Text(Self.speedNames[speed]).font(.bronzeUI(compact ? 10 : 13))
                    .foregroundStyle(selected ? .white : .white.opacity(0.5))
                    .lineLimit(1).minimumScaleFactor(0.6)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(RoundedRectangle(cornerRadius: 10).fill(selected
                ? LinearGradient(colors: [color.opacity(0.32), color.opacity(0.08)], startPoint: .top, endPoint: .bottom)
                : LinearGradient(colors: [Color.white.opacity(0.06), Color.white.opacity(0.02)], startPoint: .top, endPoint: .bottom)))
            .overlay(RoundedRectangle(cornerRadius: 10).stroke(selected ? color.opacity(0.7) : Color.white.opacity(0.08), lineWidth: 1))
            .contentShape(Rectangle())
        }.buttonStyle(.plain)
            .accessibilityAddTraits(selected ? .isSelected : [])
            .accessibilityIdentifier("bronze.organ.speed.\(speed)")
    }

    private func rotaryKnob(_ title: String, definition: BronzeProcessorParameter, key: WritableKeyPath<BronzeOrganRotary, Double>, tint: Color, multiplier: Double = 1) -> some View {
        let binding = Binding(get: { definition.normalized(rotary[keyPath: key] * multiplier) }, set: { value in
            var next = rotary; next[keyPath: key] = definition.value(value) / multiplier; model.setOrganRotary(next)
        })
        return GeometryReader { g in
            let header: CGFloat = compact ? 14 : 20
            let ring = max(1, min(g.size.height - header - (compact ? 8 : 18), g.size.width - 10))
            VStack(spacing: compact ? 2 : 6) {
                HStack(spacing: 5) {
                    Circle().fill(tint).frame(width: 5, height: 5).shadow(color: tint, radius: 3)
                    Text(title.uppercased()).font(.bronzeUI(compact ? 8 : tightHeader ? 9 : 10)).tracking(tightHeader ? 0.2 : 1.2)
                        .foregroundStyle(.white.opacity(0.6)).lineLimit(1).minimumScaleFactor(0.6)
                }.frame(height: header)
                Spacer(minLength: 0)
                BronzeEncoder(value: binding, tint: tint, label: title, text: definition.text(rotary[keyPath: key] * multiplier), definition: definition)
                    .modifier(BronzeConfigLearn(model: model, target: "rotaryParam:0:\(title)"))
                    .frame(width: ring, height: ring)
                Spacer(minLength: 0)
            }.padding(compact ? 4 : 8).frame(width: g.size.width, height: g.size.height)
        }.modifier(BronzeEncoderTile())
    }

    // MARK: Manuais

    private var organPhoto: some View {
        Image("BronzeB3Organ").resizable().aspectRatio(contentMode: .fill)
            .frame(width: photoSide, height: photoSide).clipped()
            .clipShape(RoundedRectangle(cornerRadius: 14))
            .overlay(RoundedRectangle(cornerRadius: 14).stroke(Color(bronzeHex: 0xffb45c).opacity(0.28), lineWidth: 1))
            .shadow(color: Color(bronzeHex: 0xff8a3c).opacity(0.25), radius: 10)
            .accessibilityHidden(true)
    }

    /// Dois teclados de 61 notas, um em cima do outro, num móvel de madeira com as laterais do órgão.
    private var manuals: some View {
        let cheek = LinearGradient(colors: [Color(bronzeHex: 0x6b3c22), Color(bronzeHex: 0x4a2814), Color(bronzeHex: 0x2b170b)],
                                   startPoint: .leading, endPoint: .trailing)
        return HStack(spacing: 0) {
            RoundedRectangle(cornerRadius: 6).fill(cheek).frame(width: 26)
                .overlay(RoundedRectangle(cornerRadius: 6).stroke(Color.black.opacity(0.5), lineWidth: 1))
            VStack(spacing: 0) {
                manual("UPPER", showsMIDI: true)
                manual("LOWER", showsMIDI: false)
            }
            RoundedRectangle(cornerRadius: 6).fill(cheek).frame(width: 26).scaleEffect(x: -1)
                .overlay(RoundedRectangle(cornerRadius: 6).stroke(Color.black.opacity(0.5), lineWidth: 1))
        }
        .padding(6)
        .background(RoundedRectangle(cornerRadius: 12).fill(LinearGradient(colors: [Color(bronzeHex: 0x3a2113), Color(bronzeHex: 0x1c0f07)],
                                                                          startPoint: .top, endPoint: .bottom)))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color(bronzeHex: 0xffb45c).opacity(0.18), lineWidth: 1))
        .clipShape(RoundedRectangle(cornerRadius: 12))
    }

    /// Um manual: a régua de madeira com o nome e, embaixo, as teclas (tocam como o teclado da tela).
    private func manual(_ name: String, showsMIDI: Bool) -> some View {
        let amber = Color(bronzeHex: 0xffb45c)
        return VStack(spacing: 0) {
            HStack(spacing: 6) {
                Circle().fill(amber).frame(width: 5, height: 5).shadow(color: amber, radius: 3)
                Text(name).font(.bronzeUI(9)).tracking(2).foregroundStyle(amber.opacity(0.8))
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 10).frame(height: 18)
            .frame(maxWidth: .infinity)
            .background(LinearGradient(colors: [Color(bronzeHex: 0x5a321b), Color(bronzeHex: 0x2e180b)], startPoint: .top, endPoint: .bottom))
            .overlay(alignment: .bottom) { Color.black.opacity(0.7).frame(height: 1) }
            organKeys(midiNotes: showsMIDI ? model.midiKeyboardNotes : nil, lower: !showsMIDI).frame(maxHeight: .infinity)
        }
    }

    private func organKeys(midiNotes: BronzeLiveValue<Set<Int>>?, lower: Bool) -> some View {
        BronzePerformanceKeyboard(midiNotes: midiNotes, range: BronzePerformanceKeyboardView.splitRange, organ: true) { note, pressed, velocity in
            model.setModuleScreenNote(lower ? .organLower : .organUpper, note: note, pressed: pressed, velocity: velocity)
        }.accessibilityLabel(lower ? "Manual inferior do órgão" : "Manual superior do órgão")
    }

    // MARK: Drawbars

    private var shownDrawbars: [Double] { editingLower ? model.organLowerDrawbars : model.organDrawbars }

    private var registration: String {
        let bars = shownDrawbars
        let digits = (0..<9).map { String(Int((min(1, max(0, bars[$0])) * 8).rounded())) }
        return digits[0..<2].joined() + " " + digits[2..<6].joined() + " " + digits[6..<9].joined()
    }

    private var drawbarConsole: some View {
        let amber = Color(bronzeHex: 0xffb45c)
        return VStack(spacing: compact ? 4 : 10) {
            // UPPER/LOWER no centro do cabeçalho: os dois lados ocupam a mesma largura.
            HStack(spacing: tightHeader ? 6 : 8) {
                HStack(spacing: tightHeader ? 6 : 8) {
                    Circle().fill(amber).frame(width: 6, height: 6).shadow(color: amber, radius: 4)
                    Text("DRAWBARS").font(.bronzeUI(compact ? 9 : tightHeader ? 10 : 11)).tracking(tightHeader ? 1 : 1.6).foregroundStyle(.white.opacity(0.65))
                        .fixedSize()
                }.frame(maxWidth: .infinity, alignment: .leading)
                if showsManuals {
                    HStack(spacing: compact || tightHeader ? 4 : 8) {
                        manualTab("UPPER", lower: false)
                        manualTab("LOWER", lower: true)
                    }
                }
                HStack(spacing: compact || tightHeader ? 6 : 10) {
                    if showsManuals { mapKeyboardButton.fixedSize() }
                    Text(registration).tracking(compact || tightHeader ? 1 : 2).bronzeLiveSlot { BronzeLiveContent(source: model.dragTick) { _ in Text(registration).tracking(compact || tightHeader ? 1 : 2) } }
                        .font(.system(size: compact ? 11 : tightHeader ? 13 : 15, weight: .semibold, design: .monospaced))
                        .foregroundStyle(amber).shadow(color: amber.opacity(0.6), radius: 4)
                        .padding(.horizontal, compact || tightHeader ? 8 : 12).frame(height: compact ? 20 : 28)
                        .background(Capsule().fill(Color.black.opacity(0.55)))
                        .overlay(Capsule().stroke(Color.white.opacity(0.08), lineWidth: 1))
                        .fixedSize()
                        .accessibilityLabel("Registro dos drawbars").accessibilityValue(registration)
                }.frame(maxWidth: .infinity, alignment: .trailing)
            }
            HStack(spacing: compact ? 3 : 8) {
                ForEach(0..<9, id: \.self) { index in
                    BronzeOrganDrawbar(index: index, value: Binding(get: { shownDrawbars[index] }, set: { value in
                        if editingLower { model.setOrganLowerDrawbar(index, normalized: value) } else { model.setOrganDrawbar(index, normalized: value) }
                    }), compact: compact).id(editingLower ? "lower-\(index)" : "upper-\(index)")
                }
            }.frame(maxHeight: .infinity)
        }
        .padding(compact ? 6 : 12)
        .modifier(BronzeEffectSurface(tint: amber, fill: 0x2a2116))
        .fullScreenCover(isPresented: $mappingKeyboard) { Group { BronzeOrganMapKeyboardDialog(model: model) }.bronzePhoneMargins() }
    }

    private func manualTab(_ name: String, lower: Bool) -> some View {
        let selected = editingLower == lower
        let amber = Color(bronzeHex: 0xffb45c)
        return Button { editingLower = lower } label: {
            HStack(spacing: 6) {
                Circle().fill(selected ? amber : Color.white.opacity(0.18)).frame(width: 6, height: 6)
                    .shadow(color: selected ? amber : .clear, radius: 3)
                Text(name).font(.bronzeUI(compact ? 9 : 12)).tracking(1.4)
                    .foregroundStyle(selected ? .white : .white.opacity(0.5))
            }
            .frame(width: compact ? 72 : tightHeader ? 84 : 112, height: compact ? 20 : 28)
            .background(Capsule().fill(selected ? amber.opacity(0.2) : Color.white.opacity(0.05)))
            .overlay(Capsule().stroke(selected ? amber.opacity(0.7) : Color.white.opacity(0.1), lineWidth: 1))
            .contentShape(Capsule())
        }.buttonStyle(.plain)
            .accessibilityLabel("Drawbars do \(name)").accessibilityAddTraits(selected ? .isSelected : [])
    }

    private var mapKeyboardButton: some View {
        let tint = Color(bronzeHex: 0x5ec8ff)
        return Button { mappingKeyboard = true } label: {
            HStack(spacing: 6) {
                Image(systemName: "pianokeys").font(.system(size: compact ? 9 : 12, weight: .bold))
                Text("Map Keyboard").font(.bronzeUI(compact ? 9 : tightHeader ? 10 : 11))
            }
            .foregroundStyle(.white.opacity(0.85))
            .padding(.horizontal, compact || tightHeader ? 8 : 12).frame(height: compact ? 20 : 28)
            .background(Capsule().fill(tint.opacity(0.12)))
            .overlay(Capsule().stroke(tint.opacity(0.55), lineWidth: 1))
            .contentShape(Capsule())
        }.buttonStyle(.plain)
            .accessibilityLabel("Map Keyboard: dispositivo do Upper e do Lower")
    }
}

/// Map Keyboard: qual dispositivo MIDI toca o Upper e qual toca o Lower. Padrão: o dispositivo do módulo nos dois.
struct BronzeOrganMapKeyboardDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    private var choices: [String] { ["Padrão"] + (0..<3).map { "MIDI \($0 + 1) · \(model.midiSlotName($0))" } }
    var body: some View {
        BronzeEditDialog(title: "Map Keyboard", height: 320) {
            VStack(alignment: .leading, spacing: 12) {
                row("UPPER", input: model.organUpperInput) { model.setOrganManualInputs(upper: $0, lower: model.organLowerInput) }
                row("LOWER", input: model.organLowerInput) { model.setOrganManualInputs(upper: model.organUpperInput, lower: $0) }
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
        }
    }

    private func row(_ name: String, input: Int, select: @escaping (Int) -> Void) -> some View {
        let index = (0...2).contains(input) ? input + 1 : 0
        return VStack(alignment: .leading, spacing: 4) {
            Text("Dispositivo do \(name)").font(.bronzeUI(12)).foregroundStyle(.secondary)
            BronzeStableMenu(title: choices[index], choices: choices, selected: index) { selected in
                select(selected == 0 ? -2 : selected - 1)
            }.frame(height: 44)
        }.padding(6).background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
    }
}

/// Rotor animado do gabinete: corneta e tambor giram na velocidade do Leslie, com a aceleração do Organ.
struct BronzeLeslieRotor: View {
    let hz: Double
    let ramp: Double
    let tint: Color
    let cabinet: Bool
    @State private var clock = BronzeRotorClock()
    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30, paused: hz == 0 && clock.speed < 0.01)) { timeline in
            let phase = clock.advance(to: timeline.date, target: hz, ramp: ramp)
            Canvas { context, size in
                let r = min(size.width, size.height) / 2
                let center = CGPoint(x: size.width / 2, y: size.height / 2)
                let disc = CGRect(x: center.x - r, y: center.y - r, width: r * 2, height: r * 2)
                context.fill(Path(ellipseIn: disc), with: .radialGradient(Gradient(colors: [Color(bronzeHex: 0x1c2029), Color(bronzeHex: 0x07080c)]),
                    center: center, startRadius: 0, endRadius: r))
                context.stroke(Path(ellipseIn: disc.insetBy(dx: 0.5, dy: 0.5)), with: .color(.white.opacity(0.08)), lineWidth: 1)
                // Tambor (gira mais devagar, em sentido contrário).
                var drum = context
                drum.translateBy(x: center.x, y: center.y)
                drum.rotate(by: .radians(-phase.drum * 2 * .pi))
                for k in 0..<2 {
                    let mid = Double(k) * Double.pi
                    let wedge = Path { p in
                        p.addArc(center: .zero, radius: r * 0.9, startAngle: .radians(mid - 0.55), endAngle: .radians(mid + 0.55), clockwise: false)
                        p.addArc(center: .zero, radius: r * 0.66, startAngle: .radians(mid + 0.55), endAngle: .radians(mid - 0.55), clockwise: true)
                        p.closeSubpath()
                    }
                    drum.fill(wedge, with: .color(.white.opacity(cabinet ? 0.13 : 0.07)))
                }
                // Corneta.
                var horn = context
                horn.translateBy(x: center.x, y: center.y)
                horn.rotate(by: .radians(phase.horn * 2 * .pi))
                horn.addFilter(.shadow(color: tint.opacity(0.8), radius: r * 0.08))
                let bell = Path { p in
                    p.move(to: CGPoint(x: -r * 0.05, y: 0))
                    p.addLine(to: CGPoint(x: -r * 0.2, y: -r * 0.56))
                    p.addQuadCurve(to: CGPoint(x: r * 0.2, y: -r * 0.56), control: CGPoint(x: 0, y: -r * 0.64))
                    p.addLine(to: CGPoint(x: r * 0.05, y: 0))
                    p.closeSubpath()
                }
                horn.fill(bell, with: .linearGradient(Gradient(colors: [tint, tint.opacity(0.35)]),
                    startPoint: CGPoint(x: 0, y: -r * 0.6), endPoint: .zero))
                horn.fill(Path(roundedRect: CGRect(x: -r * 0.06, y: 0, width: r * 0.12, height: r * 0.3), cornerRadius: r * 0.04),
                    with: .color(tint.opacity(0.35)))
                context.fill(Path(ellipseIn: CGRect(x: center.x - r * 0.1, y: center.y - r * 0.1, width: r * 0.2, height: r * 0.2)),
                    with: .color(Color(bronzeHex: 0x2c303a)))
                context.stroke(Path(ellipseIn: CGRect(x: center.x - r * 0.1, y: center.y - r * 0.1, width: r * 0.2, height: r * 0.2)),
                    with: .color(.white.opacity(0.15)), lineWidth: 1)
            }
        }
        .accessibilityHidden(true)
    }
}

/// Fase do rotor guardada fora do estado observado: a velocidade acompanha o alvo com a aceleração do Organ.
final class BronzeRotorClock {
    private var last: Date?
    private(set) var speed = 0.0
    private var horn = 0.0, drum = 0.0
    func advance(to date: Date, target: Double, ramp: Double) -> (horn: Double, drum: Double) {
        if last == nil { speed = target }
        let dt = last.map { min(0.1, max(0, date.timeIntervalSince($0))) } ?? 0
        last = date
        speed += (target - speed) * min(1, dt / max(0.05, ramp * 0.5))
        if target == 0, speed < 0.01 { speed = 0 }
        horn = (horn + dt * speed * 0.35).truncatingRemainder(dividingBy: 1)
        drum = (drum + dt * speed * 0.22).truncatingRemainder(dividingBy: 1)
        return (horn, drum)
    }
}

struct BronzeOrganDrawbar: View {
    let index: Int
    @Binding var value: Double
    var compact = false
    private static let footage = ["16'", "5⅓'", "8'", "4'", "2⅔'", "2'", "1⅗'", "1⅓'", "1'"]
    private static let harmonic = ["SUB", "5TH", "FUND", "8VA", "12TH", "15TH", "17TH", "19TH", "22ND"]
    /// Famílias do B3: marrons (subharmônicos), brancos (oitavas) e pretos (quintas e terças).
    private var family: Int { index < 2 ? 0 : [4, 6, 7].contains(index) ? 2 : 1 }
    private var grip: UInt32 { [0x7a3424, 0xe9e1d2, 0x1d1c21][family] }
    private var accent: Color { Color(bronzeHex: [0xff8a4c, 0xffd27a, 0x7fd8ff][family]) }
    /// Posição desenhada durante o arraste (a tela inteira só é avisada algumas vezes por segundo).
    @State private var live: Double?
    @State private var interacting = false
    @GestureState private var touching = false
    private var shown: Double { live ?? value }
    private var stage: Int { Int((min(1, max(0, shown)) * 8).rounded()) }
    private func finishDrag() {
        live = nil
        if interacting { interacting = false; BronzeInteraction.end() }
    }

    var body: some View {
        VStack(spacing: compact ? 2 : 6) {
            VStack(spacing: 1) {
                Text(Self.footage[index]).font(.bronzeUI(compact ? 10 : 15)).foregroundStyle(.white)
                    .lineLimit(1).minimumScaleFactor(0.6)
                if !compact {
                    Text(Self.harmonic[index]).font(.bronzeUI(8)).tracking(1)
                        .foregroundStyle(accent.opacity(0.75)).lineLimit(1).minimumScaleFactor(0.6)
                }
            }
            GeometryReader { proxy in
                let h = proxy.size.height, w = proxy.size.width
                let handle = min(h * 0.2, compact ? 24 : 46)
                let travel = max(1, h - handle)
                let position = CGFloat(min(1, max(0, shown)))
                let slot = min(w * 0.28, compact ? 12 : 20)
                let gripWidth = min(w * 0.82, slot * 3)
                let lit = stage
                let tint = accent
                ZStack(alignment: .top) {
                    Canvas { context, size in
                        let midX = size.width / 2
                        for s in 0...8 {
                            let y = handle / 2 + travel * CGFloat(s) / 8
                            let on = s > 0 && s <= lit
                            let color: Color = on ? tint : Color.white.opacity(0.14)
                            let inner = slot / 2 + 4, outer = inner + (s % 4 == 0 ? 9 : 6)
                            for side in [-1.0, 1.0] {
                                var p = Path()
                                p.move(to: CGPoint(x: midX + side * inner, y: y))
                                p.addLine(to: CGPoint(x: midX + side * outer, y: y))
                                context.stroke(p, with: .color(color), style: StrokeStyle(lineWidth: on ? 2 : 1.2, lineCap: .round))
                            }
                        }
                    }.allowsHitTesting(false)
                    Capsule().fill(Color.black.opacity(0.65))
                        .overlay(Capsule().stroke(Color.white.opacity(0.07), lineWidth: 1))
                        .frame(width: slot, height: h)
                    Capsule().fill(LinearGradient(colors: [tint.opacity(0.2), tint], startPoint: .top, endPoint: .bottom))
                        .frame(width: slot * 0.42, height: max(slot * 0.42, handle / 2 + position * travel))
                        .shadow(color: tint.opacity(lit > 0 ? 0.8 : 0), radius: 5)
                        .padding(.top, 2)
                        .opacity(lit > 0 ? 1 : 0.25)
                    RoundedRectangle(cornerRadius: compact ? 5 : 8)
                        .fill(LinearGradient(colors: [Color(bronzeHex: grip).opacity(1), Color(bronzeHex: grip).opacity(0.7)], startPoint: .top, endPoint: .bottom))
                        .overlay(alignment: .top) { Color.white.opacity(family == 1 ? 0.7 : 0.3).frame(height: 1).padding(.horizontal, 4) }
                        .overlay { Capsule().fill(tint).frame(width: gripWidth * 0.55, height: compact ? 2 : 3).shadow(color: tint, radius: 4) }
                        .overlay(RoundedRectangle(cornerRadius: compact ? 5 : 8).stroke(Color.black.opacity(0.6), lineWidth: 1))
                        .frame(width: gripWidth, height: handle)
                        .shadow(color: .black.opacity(0.6), radius: 4, y: 3)
                        .offset(y: position * travel)
                }
                .frame(width: w, height: h)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0).updating($touching) { _, active, _ in active = true }.onChanged { gesture in
                    if !interacting { interacting = true; BronzeInteraction.begin() }
                    let next = (min(1, max(0, Double((gesture.location.y - handle / 2) / travel))) * 8).rounded() / 8
                    live = next
                    if next != value { BronzeInteraction.write { value = next } }
                }.onEnded { _ in finishDrag() })
                .onChange(of: touching) { active in if !active { finishDrag() } }
            }
            Text("\(stage)").font(.bronzeUI(compact ? 12 : 20)).monospacedDigit()
                .foregroundStyle(stage == 0 ? Color.white.opacity(0.3) : accent)
                .shadow(color: stage == 0 ? .clear : accent.opacity(0.6), radius: 4)
        }
        .padding(.vertical, compact ? 4 : 10).padding(.horizontal, 2)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .modifier(BronzeEncoderTile())
        .onDisappear { finishDrag() }
        .accessibilityElement().accessibilityLabel("Drawbar \(Self.footage[index])").accessibilityValue("\(stage) de 8")
        .accessibilityAdjustableAction { direction in value = min(1, max(0, value + (direction == .increment ? 0.125 : -0.125))) }
    }
}

/// Botão Config do módulo: dispositivo MIDI, saída de áudio, polifonia e modo Poly/Mono.
struct BronzeModuleConfigDialog: View {
    @State private var polyphonyText = ""
    @State private var editingPolyphony = false
    @State private var channels = max(1, AVAudioSession.sharedInstance().outputNumberOfChannels)
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    let close: () -> Void
    private var config: BronzeModulePerformance { model.modulePerformance[index] }
    private var maximum: Int { BronzeModulePerformance.maximumPolyphony(index) }
    var body: some View {
        BronzeEditDialog(title: "Config", height: 440) {
            VStack(alignment: .leading, spacing: 12) {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Dispositivo MIDI").font(.bronzeUI(12)).foregroundStyle(.secondary)
                    BronzeStableMenu(title: config.input < 0 ? "Todos os dispositivos ativos" : "MIDI \(config.input + 1) · \(model.midiSlotName(config.input))",
                        choices: ["Todos os dispositivos ativos"] + (0..<3).map { "MIDI \($0 + 1) · \(model.midiSlotName($0))" }, selected: config.input + 1) { selected in
                            edit { $0.input = selected - 1 }
                        }.frame(height: 44)
                }.padding(6).background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
                VStack(alignment: .leading, spacing: 4) {
                    Text("Saída do módulo").font(.bronzeUI(12)).foregroundStyle(.secondary)
                    let routes = BronzeAudioRouteOption.available(channels: channels)
                    BronzeStableMenu(title: config.usesDefaultOutput ? "Padrão" : routes.first(where: { $0.start == config.outputStart && $0.count == config.outputCount })?.title ?? "Saída indisponível",
                        choices: ["Padrão"] + routes.map(\.title), selected: config.usesDefaultOutput ? 0 : routes.firstIndex(where: { $0.start == config.outputStart && $0.count == config.outputCount }).map { $0 + 1 } ?? -1) { selection in
                        edit {
                            $0.outputUsesDefault = selection == 0
                            if selection == 0 { $0.outputStart = model.mixer.channelStart(4); $0.outputCount = model.mixer.channelCount(4) }
                            else { $0.outputStart = routes[selection - 1].start; $0.outputCount = routes[selection - 1].count }
                        }
                    }.frame(height: 44)
                }.padding(6).background(BronzeTheme.configurationField, in: BronzeTheme.buttonShape)
                HStack(spacing: 10) {
                    Button { polyphonyText = "\(config.polyphony)"; editingPolyphony = true } label: {
                        VStack(spacing: 2) { Text("Polifonia").font(.bronzeUI(12)); Text("\(config.polyphony)").font(.bronzeUI(20)) }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .bronze)).frame(maxWidth: .infinity).frame(height: 60)
                    if index != 7 {
                        Button { edit { $0.mode = $0.mode == 0 ? 1 : 0; $0.portamento = $0.mode == 1 } } label: {
                            VStack(spacing: 0) { Text("Modo").font(.bronzeUI(12)); Text(config.mode == 0 ? "Poly" : "Mono").font(.bronzeUI(20)) }
                        }.buttonStyle(BronzeDeckButtonStyle(palette: config.mode == 0 ? .blue : .purple))
                            .frame(maxWidth: .infinity).frame(height: 60)
                    }
                }
            }
        } actions: {
            Button("Voltar") { close() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
        }
        .fullScreenCover(isPresented: $editingPolyphony) { Group {
            BronzeEditDialog(title: "Polifonia", height: 270) {
                VStack(alignment: .leading, spacing: 14) {
                    Text("Quantidade máxima de vozes").font(.bronzeUI(13))
                    TextField("1 a \(maximum)", text: $polyphonyText).keyboardType(.numberPad).textFieldStyle(BronzeNativeFieldStyle())
                    Text("Escolha entre 1 e \(maximum) vozes simultâneas para este módulo. O padrão é \(BronzeModulePerformance.defaultPolyphony(index)).").font(.bronzeUI(12))
                }
            } actions: {
                Button("Voltar") { editingPolyphony = false }.buttonStyle(BronzeConfigActionStyle(kind: .back))
                Button("OK") { if let count = Int(polyphonyText), (1...maximum).contains(count) { edit { $0.polyphony = count }; editingPolyphony = false } }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .green)).disabled(!(1...maximum).contains(Int(polyphonyText) ?? 0))
            }
        }.bronzePhoneMargins() }
        .onReceive(NotificationCenter.default.publisher(for: AVAudioSession.routeChangeNotification).receive(on: RunLoop.main)) { _ in
            channels = max(1, AVAudioSession.sharedInstance().outputNumberOfChannels)
        }
    }
    private func edit(_ change: (inout BronzeModulePerformance) -> Void) {
        var next = config; change(&next); model.setPerformance(next, moduleIndex: index)
    }
}

struct BronzeModuleEnvelopeGrid: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    let openFilter: () -> Void
    var body: some View {
        GeometryReader { page in
        VStack(spacing: gap) {
            if index != 7 {
                Color.clear.overlay { BronzeLiveContent(source: model.dragTick) { _ in BronzeEnvelopeDisplay(model: model, index: index) } }
                    .frame(height: max(70, page.size.height * 0.3))
                HStack(spacing: gap) {
                    envelope(.attack, color: .pink)
                    envelope(.hold, color: .green)
                    envelope(.decay, color: .purple)
                    // Nos quatro primeiros módulos o Sustain sobe para cá, com seu contorno.
                    if pianoRow { envelope(.sustain, color: .cyan) }
                    envelope(.release, color: .orange)
                }
            }
            GeometryReader { row in
                // Synth: Cutoff, Velocity e Gain. B3: Sustain e Modulação (sem o Gain interno).
                let columns: CGFloat = index == 6 || index == 7 ? 3 : pianoRow ? 5 : 4
                let width = max(1, (row.size.width - (columns - 1) * gap) / columns)
                HStack(spacing: gap) {
                    if pianoRow {
                        // Tuner (desafina -12...+12 st); o Low Cut divide um cartão largo com o Cutoff.
                        BronzeParameterCard(title: "Tuner", text: BronzeModulePerformance.tuningText(config.tuningValue), value: Binding(
                            get: { (config.tuningValue + 12) / 24 },
                            set: { n in var v = config; v.setTuning(n * 24 - 12); model.setPerformance(v, moduleIndex: index) }),
                            tint: .yellow, border: .yellow, definition: BronzeModulePerformance.tuningDefinition, step: 1.0 / 24)
                            .frame(width: width).accessibilityIdentifier("bronze.module.\(index).tuner")
                    } else if index != 7 { envelope(.sustain, color: .cyan).frame(width: width) }
                    if index == 6 {
                        BronzeModuleModulationCard(model: model, index: index).frame(width: width * 2 + gap)
                    } else {
                        if pianoRow {
                            // Low Cut e Cutoff num cartão só, com a largura de dois.
                            HStack(spacing: gap) {
                                BronzeParameterCard(title: "Low Cut", text: BronzeModulePerformance.lowCutText(config.lowCut), value: Binding(
                                    get: { BronzeModulePerformance.lowCutDefinition.normalized(config.lowCut) },
                                    set: { n in var v = config; v.setLowCut(BronzeModulePerformance.lowCutDefinition.value(n)); model.setPerformance(v, moduleIndex: index) }),
                                    tint: .cyan, definition: BronzeModulePerformance.lowCutDefinition)
                                    .accessibilityIdentifier("bronze.module.\(index).lowCut")
                                cutoffCard(border: .clear)
                            }
                            .frame(width: width * 2 + gap)
                        } else {
                            cutoffCard(border: .cyan).frame(width: width)
                        }
                        // Limite Velocity: slider vertical com topo e piso; fora da faixa a tecla não toca.
                        // No celular o cartão não cabe: vira um botão que abre o fader num cartão flutuante.
                        Group {
                            if BronzePlayerLayout.runsOnIPad || BronzePlayerLayout.desktopLook {
                                BronzeVelocityRangeCard(low: config.velocityFloor, high: config.velocityIgnoreAbove, change: setVelocityRange)
                            } else {
                                BronzeVelocityLimitButton(low: config.velocityFloor, high: config.velocityIgnoreAbove, change: setVelocityRange)
                            }
                        }
                        .frame(width: width).modifier(BronzeConfigLearn(model: model, target: "performance:\(index):velocity"))
                        .accessibilityIdentifier("bronze.module.\(index).velocityRange")
                    }
                    // O limiter -0.1 dBFS do Gain fica sempre ligado.
                    if BronzeToneParameter.moduleHasGain(index) { BronzeParameterCard(title: "Gain", text: BronzeToneParameter.gain.definition.text(model.moduleTones[index][.gain]), value: Binding(
                        get: { BronzeToneParameter.gain.definition.normalized(model.moduleTones[index][.gain]) },
                        set: { n in var t = model.moduleTones[index]; t[.gain] = BronzeToneParameter.gain.definition.value(n); model.setTone(t, moduleIndex: index) }), tint: .orange, border: .purple, definition: BronzeToneParameter.gain.definition).frame(width: width).modifier(BronzeConfigLearn(model: model, target: "tone:\(index):\(BronzeToneParameter.gain.index)")) }
                }
            }
        }
        }
    }
    private let gap: CGFloat = 6
    private func envelope(_ parameter: BronzeNativeAppModel.EnvelopeParameter, color: Color) -> some View {
        BronzeEnvelopeControl(model: model, index: index, parameter: parameter, color: color)
    }
    private func cutoffCard(border: Color) -> some View {
        BronzeParameterCard(title: "Cutoff", text: BronzeToneParameter.cutoff.definition.text(model.moduleTones[index][.cutoff]), value: Binding(
            get: { BronzeToneParameter.cutoff.definition.normalized(model.moduleTones[index][.cutoff]) },
            set: { n in var t = model.moduleTones[index]; t[.cutoff] = BronzeToneParameter.cutoff.definition.value(n); model.setTone(t, moduleIndex: index) }),
            tint: .cyan, border: border, topAction: index == 7 ? nil : "Envelope", action: openFilter, definition: BronzeToneParameter.cutoff.definition,
            sideAction: true)
            .modifier(BronzeConfigLearn(model: model, target: "tone:\(index):\(BronzeToneParameter.cutoff.index)"))
    }
    private var pianoRow: Bool { BronzePlayerLayout.isNormal(index) }
    private var config: BronzeModulePerformance { model.modulePerformance[index] }
    private func setVelocityRange(_ low: Int, _ high: Int) {
        var v = model.modulePerformance[index]; v.setVelocityRange(low: low, high: high); model.setPerformance(v, moduleIndex: index)
    }
}

struct BronzeEnvelopeControl: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    let parameter: BronzeNativeAppModel.EnvelopeParameter
    let color: Color
    var expanded = false
    var body: some View {
        BronzeParameterCard(title: parameter.rawValue, text: model.envelopeValueText(parameter, moduleIndex: index), value: Binding(
            get: { model.envelopeValue(parameter, moduleIndex: index) },
            set: { model.setEnvelopeValue(parameter, moduleIndex: index, normalized: $0) }), tint: color, border: color,
            definition: parameter == .sustain ? .init(parameter.rawValue, -60, 0, 0, .decibels) : .init(parameter.rawValue, 0, parameter == .attack || parameter == .hold ? 15000 : 25000, 0, .milliseconds), expanded: expanded)
            .modifier(BronzeConfigLearn(model: model, target: "env:\(index):\(BronzeNativeAppModel.EnvelopeParameter.allCases.firstIndex(of: parameter) ?? 0)"))
            // Bronze B3: envelope fixo no padrão, só para ver.
            .allowsHitTesting(index != 6).opacity(index == 6 ? 0.4 : 1)
    }
}

struct BronzeModuleModulationCard: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    var advanced: (() -> Void)? = nil
    @State private var intensityMode: Int?
    private var config: BronzeModulePerformance { model.modulePerformance[index] }
    var body: some View {
        GeometryReader { g in
            let small = g.size.height < 100
            HStack(spacing: 4) {
                Text("Mod").font(.bronzeUI(small ? 9 : 12))
                VStack(spacing: 3) {
                    HStack(spacing: 3) {
                        mode(index == 6 ? "Wheel Rotary" : "User", value: index == 6 ? 4 : 0)
                        if index == 6 {
                            Button("Toggle Rotary") { model.toggleOrganRotarySpeed() }.buttonStyle(BronzeDeckButtonStyle(palette: model.organRotaryFast ? .green : .grey, size: small ? 9 : 12))
                                .modifier(BronzeLearnOnHold(model: model, target: "rotary", tapAction: { model.toggleOrganRotarySpeed() }))
                        } else { mode("LFO", value: 1) }
                    }
                    if index != 7 { HStack(spacing: 3) { mode("Tremolo", value: 2); mode("Pan", value: 3) } }
                }
                if index != 7 {
                    VStack(spacing: 1) {
                        BronzeDial(value: Binding(get: { (config.modulationRate - 0.1) / 19.9 }, set: { n in edit { $0.modulationRate = 0.1 + n * 19.9 } }), tint: .orange, label: "Rate do Mod", displayValue: String(format: "%.2f Hz", config.modulationRate), step: 0.01 / 19.9).modifier(BronzeConfigLearn(model: model, target: "performance:\(index):modRate"))
                            .frame(width: small ? 32 : 44, height: small ? 32 : 44).disabled(config.modulationMode == 0 || config.modulationMode == 4)
                        Text(String(format: "%.2f Hz", config.modulationRate)).font(.bronzeUI(8)).foregroundStyle(.purple)
                    }.contextMenu { if let advanced { Button("Intensity", action: advanced) } }
                }
            }.padding(6).frame(width: g.size.width, height: g.size.height)
                .background(Color(bronzeHex: 0x0b0e18)).cornerRadius(4)
                .overlay(RoundedRectangle(cornerRadius: 4).stroke(Color.purple.opacity(0.8)))
        }
        .fullScreenCover(isPresented: Binding(get: { intensityMode != nil }, set: { if !$0 { intensityMode = nil } })) {
            Group { BronzeModulationIntensityDialog(model: model, moduleIndex: index, mode: intensityMode ?? 1) }.bronzePhoneMargins()
        }
    }
    @ViewBuilder private func mode(_ title: String, value: Int) -> some View {
        let button = Button(title) { edit { $0.modulationMode = value } }.buttonStyle(BronzeDeckButtonStyle(palette: config.modulationMode == value ? .green : .grey, selected: config.modulationMode == value))
        if (1...3).contains(value) {
            // Toque longo (clique direito no Mac) em LFO, Tremolo ou Pan abre a intensidade.
            button.bronzeTapHold(tap: { edit { $0.modulationMode = value } }, hold: { intensityMode = value })
                .accessibilityAction(named: "Intensidade") { intensityMode = value }
        } else {
            button
        }
    }
    private func edit(_ change: (inout BronzeModulePerformance) -> Void) { var v = config; change(&v); model.setPerformance(v, moduleIndex: index) }
}

struct BronzeModulePerformanceCards: View {
    @Environment(\.bronzeContentSize) private var contentSize
    private var compact: Bool { contentSize.height < 480 }
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    let advanced: (Int) -> Void
    @State private var pedalFocus = false
    @State private var releaseFocus = false
    @State private var feltFocus = false
    private var config: BronzeModulePerformance { model.modulePerformance[index] }

    // Volume do Release Noise no knob do modal: -40...+12 dB, como o Pedal Noise.
    private var releaseVolume: Binding<Double> {
        let range = BronzeModulePerformance.pedalNoiseRange
        return Binding(
            get: { ((config.releaseNoiseDb ?? BronzeModulePerformance.releaseNoiseDefaultDb) - range.lowerBound) / (range.upperBound - range.lowerBound) },
            set: { normalized in
                let db = (range.lowerBound + min(1, max(0, normalized)) * (range.upperBound - range.lowerBound)).rounded()
                edit { $0.releaseNoiseDb = db == BronzeModulePerformance.releaseNoiseDefaultDb ? nil : db }
            })
    }

    // Volume do Felt no knob do modal: -40...+12 dB, como os ruídos.
    private var feltVolume: Binding<Double> {
        let range = BronzeModulePerformance.pedalNoiseRange
        return Binding(
            get: { ((config.feltDb ?? BronzeModulePerformance.feltDefaultDb) - range.lowerBound) / (range.upperBound - range.lowerBound) },
            set: { normalized in
                let db = (range.lowerBound + min(1, max(0, normalized)) * (range.upperBound - range.lowerBound)).rounded()
                edit { $0.feltDb = db == BronzeModulePerformance.feltDefaultDb ? nil : db }
            })
    }

    // Volume do Pedal Noise no knob do modal: -40...+12 dB.
    private var pedalVolume: Binding<Double> {
        let range = BronzeModulePerformance.pedalNoiseRange
        return Binding(
            get: { ((config.pedalNoiseDb ?? BronzeModulePerformance.pedalNoiseDefaultDb) - range.lowerBound) / (range.upperBound - range.lowerBound) },
            set: { normalized in
                let db = (range.lowerBound + min(1, max(0, normalized)) * (range.upperBound - range.lowerBound)).rounded()
                edit { $0.pedalNoiseDb = db == BronzeModulePerformance.pedalNoiseDefaultDb ? nil : db }
            })
    }
    var body: some View {
        HStack(spacing: 4) {
            if BronzePlayerLayout.isSampleModule(index) {
                // Re-pedaling: pedal pisado com a nota ainda caindo no release a prende de onde está.
                let rePedalOn = config.rePedalingOn
                Button {} label: {
                    VStack(spacing: 1) {
                        Text("Re").font(.bronzeUI(compact ? 9 : 12))
                        Text("Pedaling").font(.bronzeUI(compact ? 9 : 12))
                        Text(rePedalOn ? "ON" : "OFF").font(.bronzeUI(compact ? 10 : 14))
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: rePedalOn ? .green : .red))
                    .bronzeTapHold(tap: { edit { $0.rePedaling = $0.rePedalingOn ? nil : true } }, hold: {})
                    .frame(width: compact ? 54 : 76)
                    .accessibilityLabel("Re Pedaling \(rePedalOn ? "ligado" : "desligado")")
                    .accessibilityHint("Pisar o pedal com a nota ainda caindo no release a mantém de onde está")
                    .accessibilityIdentifier("bronze.module.rePedaling")
                // Pedal Noise: ruído do pedal ao pisar no sustain, só com pianos.
                let available = model.pedalNoiseAvailable(index)
                let on = available && config.pedalNoiseOn
                // Toque liga/desliga; long press (clique direito no Mac) abre o volume.
                Button {} label: {
                    VStack(spacing: 1) {
                        Text("Pedal").font(.bronzeUI(compact ? 9 : 12))
                        Text("Noise").font(.bronzeUI(compact ? 9 : 12))
                        Text(on ? "ON" : "OFF").font(.bronzeUI(compact ? 10 : 14))
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: on ? .green : .red))
                    .bronzeTapHold(tap: { edit { $0.pedalNoise = $0.pedalNoiseOn ? false : nil } }, hold: { pedalFocus = true })
                    .background(BronzeKnobFocusPresenter(isPresented: $pedalFocus, value: pedalVolume, label: "Pedal Noise",
                        displayValue: String(format: "%+.0f dB", config.pedalNoiseDb ?? BronzeModulePerformance.pedalNoiseDefaultDb), step: 1 / 52, tint: .green))
                    .frame(width: compact ? 54 : 76)
                    .disabled(!available).opacity(available ? 1 : 0.4)
                    .accessibilityLabel("Pedal Noise \(on ? "ligado" : "desligado")")
                    .accessibilityHint(available ? "Segure para ajustar o volume" : "Disponível só com Grand Piano ou Upright")
                    .accessibilityAction(named: "Volume do Pedal Noise") { pedalFocus = true }
                    .accessibilityIdentifier("bronze.module.pedalNoise")
            }
            if BronzeReleaseNoise.module(index) {
                // Release Noise: o barulho do abafador a cada note off, no volume do
                // amplificador do timbre. Só com Grand Piano, Upright ou Premium.
                let available = model.releaseNoiseAvailable(index)
                let on = available && config.releaseNoiseOn
                Button {} label: {
                    VStack(spacing: 1) {
                        Text("Release").font(.bronzeUI(compact ? 9 : 12))
                        Text("Noise").font(.bronzeUI(compact ? 9 : 12))
                        Text(on ? "ON" : "OFF").font(.bronzeUI(compact ? 10 : 14))
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: on ? .green : .red))
                    .bronzeTapHold(tap: { edit { $0.releaseNoise = $0.releaseNoiseOn ? false : nil } }, hold: { releaseFocus = true })
                    .background(BronzeKnobFocusPresenter(isPresented: $releaseFocus, value: releaseVolume, label: "Release Noise",
                        displayValue: String(format: "%+.0f dB", config.releaseNoiseDb ?? BronzeModulePerformance.releaseNoiseDefaultDb), step: 1 / 52, tint: .green))
                    .frame(width: compact ? 54 : 76)
                    .disabled(!available).opacity(available ? 1 : 0.4)
                    .accessibilityLabel("Release Noise \(on ? "ligado" : "desligado")")
                    .accessibilityHint(available ? "Segure para ajustar o volume" : "Disponível só com Grand Piano, Upright ou Premium")
                    .accessibilityAction(named: "Volume do Release Noise") { releaseFocus = true }
                    .accessibilityIdentifier("bronze.module.releaseNoise")
                // Felt: o feltro do martelo, uma amostra fixa do app tocada com cada tecla
                // (Grand Piano e Upright da Pro e da Premium, e Premium > Especiales).
                let feltAvailable = model.feltAvailable(index)
                let feltOn = feltAvailable && config.feltOn
                Button {} label: {
                    VStack(spacing: 1) {
                        Text("Felt").font(.bronzeUI(compact ? 9 : 12))
                        Text(feltOn ? "ON" : "OFF").font(.bronzeUI(compact ? 10 : 14))
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: feltOn ? .green : .red))
                    .bronzeTapHold(tap: { edit { $0.felt = $0.feltOn ? false : nil } }, hold: { feltFocus = true })
                    .background(BronzeKnobFocusPresenter(isPresented: $feltFocus, value: feltVolume, label: "Felt",
                        displayValue: String(format: "%+.0f dB", config.feltDb ?? BronzeModulePerformance.feltDefaultDb), step: 1 / 52, tint: .green))
                    .frame(width: compact ? 54 : 76)
                    .disabled(!feltAvailable).opacity(feltAvailable ? 1 : 0.4)
                    .accessibilityLabel("Felt \(feltOn ? "ligado" : "desligado")")
                    .accessibilityHint(feltAvailable ? "Segure para ajustar o volume" : "Disponível só com Grand Piano, Upright ou Especiales")
                    .accessibilityAction(named: "Volume do Felt") { feltFocus = true }
                    .accessibilityIdentifier("bronze.module.felt")
            }
            Button(action: { advanced(1) }) {
                HStack(spacing: 3) {
                    Text("Velocity").foregroundStyle(.black).font(.bronzeUI(compact ? 11 : 15))
                    Text(["Soft", "Middle", "Hard", "Fixed", "User", "Global"][min(5, max(0, config.velocityMode ?? 4))]).font(.bronzeUI(9))
                    Canvas { context, size in
                        var curve = Path()
                        let inputs = config.velocityInputs ?? BronzeVelocityInputs.grid
                        for i in 0..<5 {
                            let point = CGPoint(x: CGFloat(inputs[i]) / 127 * size.width, y: (1 - Double(config.velocityCurve[i]) / 127) * size.height)
                            if i == 0 { curve.move(to: point) } else { curve.addLine(to: point) }
                        }
                        context.stroke(curve, with: .color(.white), lineWidth: 2)
                    }.frame(height: 32)
                }.padding(compact ? 4 : 12).frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(LinearGradient(colors: [Color(bronzeHex: 0x7763ff), Color(bronzeHex: 0x31227c)], startPoint: .topLeading, endPoint: .bottomTrailing))
            }.buttonStyle(.plain).modifier(BronzeDeckSurface(radius: 3))
            if BronzePlayerLayout.isSampleModule(index) {
                HStack(spacing: 3) {
                    VStack(spacing: 2) {
                        HStack(spacing: 2) {
                            Button("Sync") { edit { $0.glideSync.toggle() } }.buttonStyle(BronzeDeckButtonStyle(palette: config.glideSync ? .green : .red))
                            Button(config.portamento ? "Portamento" : "Auto") { edit { $0.portamento.toggle(); $0.mode = $0.portamento ? 1 : 0 } }.buttonStyle(BronzeDeckButtonStyle(palette: config.portamento ? .green : .grey))
                        }
                        HStack(spacing: 2) {
                            Button("Settings", action: { advanced(3) }).buttonStyle(BronzeDeckButtonStyle(palette: .grey))
                            // Amp (antigo No Sens): o toque abre a tela do amplificador, com a
                            // curva (Soft/Middle/Hard/Fixed/User) e a % dele. 0% = o antigo No Sens.
                            Button("Amp") { advanced(4) }.buttonStyle(BronzeDeckButtonStyle(palette: .yellow))
                                .accessibilityValue("\(config.velocityDepth)%")
                                .accessibilityHint("Abre a curva do amplificador")
                                .accessibilityIdentifier("bronze.module.amp")
                        }
                    }
                    VStack(spacing: 2) {
                        Text(config.portamento ? "Portamento" : "Glide").font(.bronzeUI(compact ? 8 : 11)).lineLimit(1).minimumScaleFactor(0.7)
                        BronzeDial(value: Binding(get: { config.glideTime(bpm: model.tempo) / 5000 }, set: { value in edit { $0.glideMs = value * 5000 } }), tint: .cyan, label: config.portamento ? "Portamento" : "Glide", displayValue: String(format: "%.0f ms", config.glideTime(bpm: model.tempo)), step: 1.0 / 5000).modifier(BronzeConfigLearn(model: model, target: "performance:\(index):glide")).frame(width: compact ? 30 : 44, height: compact ? 30 : 44).disabled(config.glideSync)
                        Text(String(format: "%.0f ms", config.glideTime(bpm: model.tempo))).font(.bronzeUI(compact ? 9 : 12)).foregroundStyle(.cyan)
                    }.frame(width: compact ? 52 : 88)
                }.padding(compact ? 3 : 8).frame(maxWidth: .infinity).modifier(BronzeDeckSurface(radius: 3))
            }
            BronzeModuleModulationCard(model: model, index: index, advanced: { advanced(2) })
                .frame(maxWidth: .infinity)

        }.frame(height: compact ? 62 : 82)
    }
    private func edit(_ change: (inout BronzeModulePerformance) -> Void) {
        var next = config; change(&next); model.setPerformance(next, moduleIndex: index)
    }
}

// Native equivalents of the current Android parameter cards. The workspace
// stretches; the dial keeps its physical size instead of scaling the whole UI.
struct BronzeConfigActionStyle: ButtonStyle {
    enum Kind { case back, on, off, reset }
    let kind: Kind
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        let colors: [UInt32] = kind == .back ? [0xaaa6b0, 0x77737e] : kind == .on ? [0x38d97b, 0x087438] : kind == .off ? [0xf15a50, 0x891c18] : [0x322720, 0x100c0a]
        return configuration.label.font(.bronzeUI(15)).foregroundStyle(kind == .back ? .black : kind == .reset ? Color.bronzeLight : .white)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(LinearGradient(colors: colors.map(Color.init(bronzeHex:)), startPoint: .topLeading, endPoint: .bottomTrailing))
            .clipShape(BronzeTheme.buttonShape)
            .overlay(BronzeTheme.buttonShape.stroke(kind == .reset ? Color.clear : .white.opacity(0.3)))
            .brightness(configuration.isPressed ? 0.1 : 0).opacity(enabled ? 1 : 0.5)
    }
}
struct BronzeConfigTabStyle: ButtonStyle {
    let palette: BronzeDeckPalette
    let selected: Bool
    var size: CGFloat = 10
    private var color: Color {
        let hex: UInt32
        switch palette {
        case .cyan: hex = 0x2fb8e6
        case .yellow: hex = 0xd8a33a
        case .purple: hex = 0x9a6bf0
        case .green: hex = 0x3fd07a
        case .pink: hex = 0xef5da8
        case .red: hex = 0xff5f45
        case .blue: hex = 0x2f7ce6
        default: hex = 0xcd8836
        }
        return Color(bronzeHex: hex)
    }
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.font(.bronzeUI(size)).lineLimit(1).minimumScaleFactor(0.65).foregroundStyle(.white)
            .frame(maxWidth: .infinity, maxHeight: .infinity).padding(.horizontal, 3)
            .background(LinearGradient(colors: selected ? [color.opacity(0.85), color] : [color.opacity(0.32), Color(bronzeHex: 0x0c090e)], startPoint: .top, endPoint: .bottom))
            .clipShape(BronzeTheme.buttonShape)
            .overlay(BronzeTheme.buttonShape.stroke(selected ? .white : color.opacity(0.7), lineWidth: selected ? 2 : 1))
            .brightness(configuration.isPressed ? 0.12 : 0)
    }
}
struct BronzeEffectSurface: ViewModifier {
    var tint: Color = .clear
    var fill: UInt32 = 0x382f22
    func body(content: Content) -> some View {
        let accent = tint == .clear ? Color.bronzeLight : tint
        return content.padding(.horizontal, 10).padding(.top, 14).padding(.bottom, 10)
            .background(
                ZStack(alignment: .top) {
                    LinearGradient(colors: [Color(bronzeHex: fill).opacity(0.5), Color(bronzeHex: 0x0a0c11)], startPoint: .top, endPoint: .bottom)
                    Capsule().fill(accent).frame(height: 3).padding(.horizontal, 60).padding(.top, 5)
                        .shadow(color: accent, radius: 6)
                }
            )
            .clipShape(RoundedRectangle(cornerRadius: 18))
            .overlay(RoundedRectangle(cornerRadius: 18).stroke(Color.white.opacity(0.07), lineWidth: 1))
    }
}
/// Limite Velocity: um slider vertical com duas alças. A de cima é o topo (acima dele a tecla não toca) e a
/// de baixo é o piso (abaixo dele a tecla também não toca). Arrastar perto de uma alça move essa alça.
struct BronzeVelocityRangeCard: View {
    let low: Int
    let high: Int
    let change: (Int, Int) -> Void
    @State private var dragging: Bool?  // true = topo, false = piso
    /// Faixa desenhada durante o arraste (a tela inteira só é avisada algumas vezes por segundo).
    @State private var live: (low: Int, high: Int)?
    @GestureState private var touching = false
    @Environment(\.bronzeLearnAction) private var learn
    private let tint = Color(bronzeHex: 0x9d8cff)

    private func finishDrag() {
        live = nil
        if dragging != nil { dragging = nil; BronzeInteraction.end() }
    }

    var body: some View {
        let low = live?.low ?? self.low, high = live?.high ?? self.high
        return GeometryReader { g in
            let small = g.size.height < 120
            let label: CGFloat = small ? 9 : 12
            VStack(spacing: 4) {
                Text("Limite Velocity").font(.bronzeUI(label)).foregroundStyle(.white.opacity(0.8)).lineLimit(1).minimumScaleFactor(0.6)
                // Trilho no meio com a altura toda; o topo fica ao lado em cima e o piso ao lado embaixo.
                HStack(spacing: 8) {
                    Color.clear.frame(maxWidth: .infinity)
                    GeometryReader { track in
                        let thumb: CGFloat = small ? 14 : 18
                        let travel = max(1, track.size.height - thumb)
                        let y: (Int) -> CGFloat = { thumb / 2 + travel * (1 - CGFloat($0) / 127) }
                        let x = track.size.width / 2
                        ZStack {
                            Capsule().fill(Color.black.opacity(0.55)).frame(width: 8, height: travel).position(x: x, y: track.size.height / 2)
                            Capsule().fill(tint).frame(width: 8, height: max(2, y(low) - y(high))).position(x: x, y: (y(low) + y(high)) / 2)
                            thumbView(size: thumb, top: true).position(x: x, y: y(high))
                            thumbView(size: thumb, top: false).position(x: x, y: y(low))
                        }
                        .contentShape(Rectangle())
                        .gesture(DragGesture(minimumDistance: 0).updating($touching) { _, active, _ in active = true }.onChanged { gesture in
                            let value = Int((127 * (1 - (gesture.location.y - thumb / 2) / travel)).rounded())
                            let clamped = min(127, max(0, value))
                            // Primeiro toque escolhe a alça mais perto; empatadas, a de cima se o dedo está acima.
                            if dragging == nil {
                                let toTop = abs(gesture.startLocation.y - y(high)), toBottom = abs(gesture.startLocation.y - y(low))
                                dragging = toTop == toBottom ? gesture.startLocation.y <= y(high) : toTop < toBottom
                                BronzeInteraction.begin()
                            }
                            let next = dragging == true ? (low: low, high: max(clamped, low)) : (low: min(clamped, high), high: high)
                            guard next.low != low || next.high != high else { return }
                            live = next
                            BronzeInteraction.write { change(next.low, next.high) }
                        }.onEnded { _ in finishDrag() })
                        .onChange(of: touching) { active in if !active { finishDrag() } }
                    }
                    .frame(width: (small ? 14 : 18) * 1.7 + 6)
                    VStack(alignment: .leading) {
                        Text("\(high)").font(.bronzeUI(label - 1)).foregroundStyle(Color.bronzeLight).monospacedDigit()
                        Spacer(minLength: 0)
                        Text("\(low)").font(.bronzeUI(label - 1)).foregroundStyle(Color.bronzeLight).monospacedDigit()
                    }.frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .padding(5).frame(width: g.size.width, height: g.size.height)
            .modifier(BronzeEncoderTile())
        }
        // Segurar parado abre o MIDI Learn (o CC move o topo), como nos knobs.
        .simultaneousGesture(LongPressGesture(minimumDuration: 0.6).onEnded { _ in learn?() })
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Limite Velocity")
        .accessibilityValue("de \(low) a \(high)")
        .accessibilityAdjustableAction { direction in
            change(low, min(127, max(low, high + (direction == .increment ? 1 : -1))))
        }
    }

    private func thumbView(size: CGFloat, top: Bool) -> some View {
        RoundedRectangle(cornerRadius: 3)
            .fill(LinearGradient(colors: [Color(bronzeHex: 0xe8e4f2), Color(bronzeHex: 0x9a96a6)], startPoint: .top, endPoint: .bottom))
            .frame(width: size * 1.7, height: size * 0.7)
            .overlay(RoundedRectangle(cornerRadius: 3).stroke(top ? tint : Color.white.opacity(0.5), lineWidth: 1))
            .shadow(color: .black.opacity(0.5), radius: 2, y: 1)
    }
}

struct BronzeParameterCard: View {
    let title: String
    /// Lido de novo a cada passo do arraste, sem esperar a tela.
    let text: () -> String
    @Binding var value: Double
    var tint: Color = .cyan
    var border: Color = .clear
    var topAction: String? = nil
    var action: (() -> Void)? = nil
    // Liga/desliga no botão do topo (cinza desligado, roxo ligado).
    var topSelected: Bool? = nil
    var definition: BronzeProcessorParameter? = nil
    var step = 0.01
    var expanded = false
    var knobToggle: BronzeKnobToggle? = nil
    /// O botão do topo vai para o lado, estreito, e o knob fica à esquerda (Cutoff).
    var sideAction = false
    /// Sem a placa de fundo (quando já está dentro de outra).
    var plain = false

    init(title: String, text: @escaping @autoclosure () -> String, value: Binding<Double>, tint: Color = .cyan, border: Color = .clear,
         topAction: String? = nil, action: (() -> Void)? = nil, topSelected: Bool? = nil, definition: BronzeProcessorParameter? = nil,
         step: Double = 0.01, expanded: Bool = false, knobToggle: BronzeKnobToggle? = nil, sideAction: Bool = false, plain: Bool = false) {
        self.title = title; self.text = text; _value = value; self.tint = tint; self.border = border
        self.topAction = topAction; self.action = action; self.topSelected = topSelected; self.definition = definition
        self.step = step; self.expanded = expanded; self.knobToggle = knobToggle; self.sideAction = sideAction; self.plain = plain
    }

    var body: some View {
        if sideAction, let topAction, let action {
            sideLayout(topAction, action: action)
        } else {
            stackedLayout
        }
    }

    private func sideLayout(_ topAction: String, action: @escaping () -> Void) -> some View {
        // Celular: botão só com a largura do nome. Mac e iPad têm espaço: ~40% do cartão.
        let phone = UIDevice.current.userInterfaceIdiom == .phone
        return GeometryReader { g in
            HStack(spacing: phone ? 4 : 8) {
                BronzeParameterCard(title: title, text: text(), value: $value, tint: tint, definition: definition, step: step, knobToggle: knobToggle, plain: true)
                Button(topAction, action: action)
                    .buttonStyle(BronzeDeckButtonStyle(palette: topSelected.map { $0 ? .purple : .grey } ?? .cyan,
                                                       selected: topSelected ?? false, size: phone ? 9 : (BronzePlayerLayout.desktopLook ? 14 : 12)))
                    .fixedSize(horizontal: phone, vertical: false)
                    .frame(width: phone ? nil : max(70, g.size.width * 0.4), height: phone ? 24 : min(40, max(28, g.size.height * 0.26)))
                    .accessibilityAddTraits(topSelected == true ? .isSelected : [])
            }
            .padding(.trailing, phone ? 5 : 8)
            .frame(width: g.size.width, height: g.size.height)
        }
        .modifier(BronzeEncoderTile())
    }

    // Encoder de estúdio: anel de LEDs com o valor no centro. Arrastar no anel ajusta direto;
    // tocar abre o ajuste fino; segurar parado abre o MIDI Learn.
    private var stackedLayout: some View {
        GeometryReader { g in
            let small = g.size.height < 120
            let labelSize: CGFloat = expanded ? min(18, max(10, g.size.width / 10)) : (small ? 8 : 10)
            let header: CGFloat = topAction == nil ? labelSize + 6 : (small ? 22 : 28)
            let ring = max(1, min(expanded ? 260 : 170, g.size.height - header - (small ? 6 : 14), g.size.width - 10))
            VStack(spacing: small ? 2 : 6) {
                if let topAction, let action {
                    Button(topAction, action: action)
                        .buttonStyle(BronzeDeckButtonStyle(palette: topSelected.map { $0 ? .purple : .grey } ?? .cyan,
                                                           selected: topSelected ?? false, size: 10))
                        .frame(height: small ? 22 : 28)
                        .accessibilityAddTraits(topSelected == true ? .isSelected : [])
                } else {
                    HStack(spacing: 5) {
                        Circle().fill(tint).frame(width: 5, height: 5).shadow(color: tint, radius: 3)
                        Text(title.uppercased()).font(.bronzeUI(labelSize)).tracking(1.2)
                            .foregroundStyle(.white.opacity(0.6)).lineLimit(1).minimumScaleFactor(0.6)
                    }.frame(height: header)
                }
                Spacer(minLength: 0)
                BronzeEncoder(value: $value, tint: tint, label: title, text: text(), definition: definition, step: step, toggle: knobToggle)
                    .frame(width: ring, height: ring)
                Spacer(minLength: 0)
            }.padding(small ? 4 : 8).frame(width: g.size.width, height: g.size.height)
                .modifier(BronzeEncoderTile(enabled: !plain))
        }
    }

}



/// Placa discreta dos encoders: sem borda colorida, só um vidro escuro.
/// Celular: o Limite Velocity é um botão com a faixa; tocar abre o fader num cartão flutuante
/// (igual ao foco do knob) e tocar fora fecha. Segurar continua abrindo o MIDI Learn.
struct BronzeVelocityLimitButton: View {
    let low: Int
    let high: Int
    let change: (Int, Int) -> Void
    @State private var open = false
    @Environment(\.bronzeLearnAction) private var learn
    var body: some View {
        VStack(spacing: 6) {
            Text("Limite Velocity").font(.bronzeUI(12)).foregroundStyle(.white.opacity(0.8))
                .lineLimit(2).multilineTextAlignment(.center).minimumScaleFactor(0.6)
            Text("\(low)–\(high)").font(.bronzeUI(15)).foregroundStyle(Color.bronzeLight).monospacedDigit()
        }
        .padding(6).frame(maxWidth: .infinity, maxHeight: .infinity)
        .modifier(BronzeEncoderTile())
        .contentShape(Rectangle())
        .onTapGesture { open = true }
        .onLongPressGesture(minimumDuration: 0.6) { learn?() }
        .background(BronzeVelocityPopPresenter(isPresented: $open, low: low, high: high, change: change))
        .accessibilityElement(children: .ignore)
        .accessibilityAddTraits(.isButton)
        .accessibilityLabel("Limite Velocity")
        .accessibilityValue("de \(low) a \(high)")
        .accessibilityAction { open = true }
    }
}

final class BronzeVelocityPopState: ObservableObject {
    @Published var low = 0
    @Published var high = 127
    var change: (Int, Int) -> Void = { _, _ in }
    var close: () -> Void = {}
}

/// Apresenta o cartão flutuante por cima de tudo (overFullScreen, como o BronzeKnobFocusPresenter).
struct BronzeVelocityPopPresenter: UIViewRepresentable {
    @Binding var isPresented: Bool
    let low: Int
    let high: Int
    let change: (Int, Int) -> Void
    func makeCoordinator() -> Coordinator { Coordinator(self) }
    func makeUIView(context: Context) -> UIView {
        let view = UIView(); view.isUserInteractionEnabled = false
        return view
    }
    func updateUIView(_ view: UIView, context: Context) {
        let coordinator = context.coordinator
        coordinator.parent = self
        guard isPresented || coordinator.isVisible else { return }
        DispatchQueue.main.async { [weak view, weak coordinator] in
            guard let view, let coordinator else { return }
            coordinator.synchronize()
            if coordinator.parent.isPresented { coordinator.show(from: view) } else { coordinator.hide() }
        }
    }
    static func dismantleUIView(_ view: UIView, coordinator: Coordinator) { coordinator.hide() }

    final class Coordinator {
        var parent: BronzeVelocityPopPresenter
        let state = BronzeVelocityPopState()
        private var controller: BronzeVelocityPopController?
        var isVisible: Bool { controller != nil }
        init(_ parent: BronzeVelocityPopPresenter) {
            self.parent = parent
            state.change = { [weak self] low, high in self?.parent.change(low, high) }
            state.close = { [weak self] in
                self?.parent.isPresented = false
                self?.hide()
            }
        }
        func synchronize() {
            if state.low != parent.low { state.low = parent.low }
            if state.high != parent.high { state.high = parent.high }
        }
        func show(from source: UIView) {
            guard controller == nil, source.window != nil else { return }
            var responder: UIResponder? = source
            while responder != nil && !(responder is UIViewController) { responder = responder?.next }
            guard var presenter = responder as? UIViewController else { return }
            while let presented = presenter.presentedViewController { presenter = presented }
            guard !presenter.isBeingDismissed, !presenter.isBeingPresented else { return }
            let next = BronzeVelocityPopController(rootView: BronzeVelocityPopPanel(state: state))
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

final class BronzeVelocityPopController: UIHostingController<BronzeVelocityPopPanel> {
    var orientationMask: UIInterfaceOrientationMask = .landscape
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { orientationMask }
    override var prefersStatusBarHidden: Bool { true }
}

struct BronzeVelocityPopPanel: View {
    @ObservedObject var state: BronzeVelocityPopState
    private let tint = Color(bronzeHex: 0x9d8cff)
    var body: some View {
        ZStack {
            Color.black.opacity(0.45).ignoresSafeArea().onTapGesture { state.close() }
            BronzeVelocityRangeCard(low: state.low, high: state.high) { low, high in
                state.low = low; state.high = high
                state.change(low, high)
            }
            .frame(width: 220, height: 260)
            .padding(.horizontal, 14).padding(.vertical, 12)
            .background(Color(bronzeHex: 0x0d0c10).opacity(0.96))
            .clipShape(RoundedRectangle(cornerRadius: 22))
            .overlay(RoundedRectangle(cornerRadius: 22).stroke(tint.opacity(0.8), lineWidth: 1.5))
            .shadow(color: .black.opacity(0.7), radius: 25, y: 16)
            .shadow(color: tint.opacity(0.22), radius: 15)
            .accessibilityIdentifier("bronze.velocity.focus")
        }.bronzePhoneKeyboard().preferredColorScheme(.dark)
    }
}

struct BronzeEncoderTile: ViewModifier {
    var enabled = true
    func body(content: Content) -> some View {
        if enabled {
            content
                .background(LinearGradient(colors: [Color.white.opacity(0.055), Color.white.opacity(0.015)], startPoint: .top, endPoint: .bottom))
                .clipShape(RoundedRectangle(cornerRadius: 14))
                .overlay(RoundedRectangle(cornerRadius: 14).stroke(Color.white.opacity(0.07), lineWidth: 1).allowsHitTesting(false))
        } else {
            content
        }
    }
}

/// Encoder com colar de LEDs (300°). Parâmetros com zero no meio (Tuner, ganhos) acendem a partir do zero.
struct BronzeEncoder: View {
    @Environment(\.bronzeLearnAction) private var learn
    @Environment(\.isEnabled) private var enabled
    @Binding var value: Double
    let tint: Color
    let label: String
    /// Lido de novo a cada passo do arraste, sem esperar a tela.
    let text: () -> String
    var definition: BronzeProcessorParameter? = nil
    var step = 0.01
    var toggle: BronzeKnobToggle? = nil
    /// false: valor só fora do knob (knobs pequenos do topo).
    var showsText = true
    @State private var focused = false
    @State private var dragStart: Double?
    @State private var dragged = false
    @State private var held = false
    @State private var press = 0
    /// Posição desenhada durante o arraste: o knob segue o dedo sem esperar a tela inteira.
    @State private var liveValue: Double?
    @State private var interacting = false
    @GestureState private var touching = false

    init(value: Binding<Double>, tint: Color, label: String, text: @escaping @autoclosure () -> String,
         definition: BronzeProcessorParameter? = nil, step: Double = 0.01, toggle: BronzeKnobToggle? = nil, showsText: Bool = true) {
        _value = value; self.tint = tint; self.label = label; self.text = text
        self.definition = definition; self.step = step; self.toggle = toggle; self.showsText = showsText
    }

    private var clamped: Double { min(1, max(0, value.isFinite ? value : 0)) }
    /// O cartão do ajuste fino também move só este knob; a tela é avisada ao soltar.
    private var focusValue: Binding<Double> {
        Binding(get: { value }, set: { next in
            liveValue = next
            BronzeInteraction.write { value = next }
        })
    }
    private func finishDrag() {
        liveValue = nil
        if interacting { interacting = false; BronzeInteraction.end() }
    }
    private var origin: Double {
        guard let d = definition, d.minimum < 0, d.maximum > 0 else { return 0 }
        return min(1, max(0, d.normalized(0)))
    }

    var body: some View {
        GeometryReader { g in
            let side = max(1, min(g.size.width, g.size.height))
            let segments = side < 70 ? 17 : 31
            let shown = liveValue ?? clamped
            ZStack {
                BronzeEncoderRing(value: shown, origin: origin, tint: tint, lit: true, count: segments).blur(radius: side * 0.03).opacity(dragStart == nil ? 0.55 : 0.9)
                BronzeEncoderRing(value: shown, origin: origin, tint: tint, lit: false, count: segments)
                Circle()
                    .fill(RadialGradient(colors: [Color(bronzeHex: 0x2c303a), Color(bronzeHex: 0x0b0d12)], center: UnitPoint(x: 0.35, y: 0.3), startRadius: 0, endRadius: side * 0.4))
                    .overlay(Circle().stroke(Color.white.opacity(0.09), lineWidth: 1))
                    .shadow(color: .black.opacity(0.7), radius: side * 0.04, y: side * 0.02)
                    .padding(side * 0.17)
                Circle().fill(tint).frame(width: side * 0.05, height: side * 0.05)
                    .shadow(color: tint, radius: 3)
                    .offset(y: -side * 0.27)
                    .rotationEffect(.degrees(-150 + shown * 300))
                if showsText && side >= 50 {
                    Text(text()).font(.bronzeUI(max(8, side * 0.12))).foregroundStyle(.white)
                        .lineLimit(1).minimumScaleFactor(0.45).monospacedDigit()
                        .frame(width: side * 0.48)
                }
            }
            .frame(width: g.size.width, height: g.size.height)
            // Desenho pela GPU (anel, brilho e sombras); a margem deixa o brilho sem corte.
            .padding(side * 0.08).drawingGroup().padding(-side * 0.08)
            .contentShape(Circle())
            .gesture(DragGesture(minimumDistance: 0)
                .updating($touching) { _, active, _ in active = true }
                .onChanged { gesture in
                    guard enabled else { return }
                    if dragStart == nil {
                        dragStart = clamped; dragged = false; held = false; press += 1
                        let current = press
                        if learn != nil {
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.6) {
                                if press == current, dragStart != nil, !dragged { held = true; learn?() }
                            }
                        }
                    }
                    let dx = gesture.translation.width, dy = -gesture.translation.height
                    if !dragged, !held, hypot(dx, dy) > 6 {
                        dragged = true
                        if !interacting { interacting = true; BronzeInteraction.begin() }
                    }
                    guard dragged, let start = dragStart else { return }
                    let raw = min(1, max(0, start + (dy + dx * 0.4) / max(160, side * 2.2)))
                    let next = min(1, max(0, step > 0 ? (raw / step).rounded() * step : raw))
                    liveValue = next
                    if abs(next - value) > 1e-9 { BronzeInteraction.write { value = next } }
                }
                .onEnded { _ in
                    if enabled, !dragged, !held { focused = true }
                    dragStart = nil; press += 1
                    finishDrag()
                })
            // Gesto cancelado pelo sistema (sem onEnded): solta o arraste do mesmo jeito.
            .onChange(of: touching) { active in if !active { dragStart = nil; finishDrag() } }
        }
        // O apresentador (view UIKit) só existe com o ajuste fino aberto: uma por knob, sempre presente,
        // pesava em toda atualização do Settings. Ao fechar, ele sai e o desmonte fecha o cartão.
        .background { if focused {
            BronzeKnobFocusPresenter(isPresented: $focused, value: focusValue, label: label,
                displayValue: text(), definition: definition, step: step, tint: tint, toggle: toggle)
        } }
        .opacity(enabled ? 1 : 0.4)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(label).accessibilityValue(text())
        .onChange(of: focused) { open in if !open { liveValue = nil } }
        .accessibilityHint("Arraste para ajustar ou toque para o ajuste fino")
        .accessibilityAdjustableAction { direction in
            value = min(1, max(0, value + (direction == .increment ? 0.02 : -0.02)))
        }
        .accessibilityAction { focused = true }
        .onDisappear { focused = false; finishDrag() }
    }
}

struct BronzeEncoderRing: View {
    let value: Double
    let origin: Double
    let tint: Color
    /// true: só os LEDs acesos (camada do brilho).
    let lit: Bool
    var count = 31
    var body: some View {
        Canvas { context, size in
            let side = min(size.width, size.height)
            let center = CGPoint(x: size.width / 2, y: size.height / 2)
            let outer = side * 0.48, inner = side * 0.385
            let low = min(origin, value) - 0.0001, high = max(origin, value) + 0.0001
            for i in 0..<count {
                let t = Double(i) / Double(count - 1)
                let on = t >= low && t <= high
                if lit && !on { continue }
                let angle = (-240 + t * 300) * Double.pi / 180
                var path = Path()
                path.move(to: CGPoint(x: center.x + cos(angle) * inner, y: center.y + sin(angle) * inner))
                path.addLine(to: CGPoint(x: center.x + cos(angle) * outer, y: center.y + sin(angle) * outer))
                context.stroke(path, with: .color(on ? tint : Color.white.opacity(0.08)),
                               style: StrokeStyle(lineWidth: max(1.5, side * 0.03), lineCap: .round))
            }
        }
        .allowsHitTesting(false)
    }
}

/// Visor do envelope: a curva AHDSR desenhada com os valores do módulo, ao vivo.
struct BronzeEnvelopeDisplay: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    private typealias Parameter = BronzeNativeAppModel.EnvelopeParameter
    private let colors: [Parameter: Color] = [.attack: .pink, .hold: .green, .decay: .purple, .sustain: .cyan, .release: .orange]
    var body: some View {
        GeometryReader { g in
            let labels: CGFloat = g.size.height < 110 ? 14 : 20
            let pad: CGFloat = 14
            let width = max(1, g.size.width - pad * 2)
            let top = pad + 10, bottom = max(top + 1, g.size.height - pad - labels)
            let height = bottom - top
            let v: (Parameter) -> Double = { sqrt(min(1, max(0, model.envelopeValue($0, moduleIndex: index)))) }
            let segments = [0.05 + 0.9 * v(.attack), 0.9 * v(.hold), 0.05 + 0.9 * v(.decay), 0.6, 0.05 + 0.9 * v(.release)]
            let scale = width / segments.reduce(0, +)
            let sustainY = top + (1 - min(1, max(0, model.envelopeValue(.sustain, moduleIndex: index)))) * height
            let x0 = pad
            let x1 = x0 + segments[0] * scale, x2 = x1 + segments[1] * scale, x3 = x2 + segments[2] * scale
            let x4 = x3 + segments[3] * scale, x5 = x4 + segments[4] * scale
            let curve = Path { p in
                p.move(to: CGPoint(x: x0, y: bottom))
                p.addLine(to: CGPoint(x: x1, y: top))
                p.addLine(to: CGPoint(x: x2, y: top))
                p.addQuadCurve(to: CGPoint(x: x3, y: sustainY), control: CGPoint(x: x2 + (x3 - x2) * 0.15, y: sustainY))
                p.addLine(to: CGPoint(x: x4, y: sustainY))
                p.addQuadCurve(to: CGPoint(x: x5, y: bottom), control: CGPoint(x: x4 + (x5 - x4) * 0.15, y: bottom))
            }
            ZStack(alignment: .topLeading) {
                Path { p in
                    for i in 1..<12 { let x = pad + width * CGFloat(i) / 12; p.move(to: CGPoint(x: x, y: top)); p.addLine(to: CGPoint(x: x, y: bottom)) }
                    for i in 0...4 { let y = top + height * CGFloat(i) / 4; p.move(to: CGPoint(x: pad, y: y)); p.addLine(to: CGPoint(x: pad + width, y: y)) }
                }.stroke(Color.white.opacity(0.045), lineWidth: 1)
                Path { p in p.addPath(curve); p.addLine(to: CGPoint(x: x0, y: bottom)); p.closeSubpath() }
                    .fill(LinearGradient(colors: [Color.bronzeLight.opacity(0.38), Color.bronzeLight.opacity(0.02)], startPoint: .top, endPoint: .bottom))
                curve.stroke(Color.bronzeLight.opacity(0.5), style: StrokeStyle(lineWidth: 6, lineCap: .round, lineJoin: .round)).blur(radius: 5)
                curve.stroke(Color.bronzeLight, style: StrokeStyle(lineWidth: 2.2, lineCap: .round, lineJoin: .round))
                ForEach(Array(zip([Parameter.attack, .hold, .decay, .sustain, .release], [CGPoint(x: x1, y: top), CGPoint(x: x2, y: top), CGPoint(x: x3, y: sustainY), CGPoint(x: x4, y: sustainY), CGPoint(x: x5, y: bottom)])), id: \.0) { item in
                    Circle().fill(colors[item.0] ?? .white).frame(width: 9, height: 9)
                        .overlay(Circle().stroke(Color.black.opacity(0.6), lineWidth: 1.5))
                        .shadow(color: colors[item.0] ?? .white, radius: 4)
                        .position(item.1)
                }
                ForEach(Array(zip([Parameter.attack, .hold, .decay, .sustain, .release], [(x0 + x1) / 2, (x1 + x2) / 2, (x2 + x3) / 2, (x3 + x4) / 2, (x4 + x5) / 2])), id: \.0) { item in
                    HStack(spacing: 3) {
                        Text(String(item.0.rawValue.prefix(1))).foregroundStyle(colors[item.0] ?? .white)
                        Text(model.envelopeValueText(item.0, moduleIndex: index)).foregroundStyle(.white.opacity(0.7))
                    }
                    .font(.bronzeUI(labels < 20 ? 8 : 10)).lineLimit(1).fixedSize()
                    .position(x: item.1, y: bottom + labels / 2 + 4)
                }
                Text("ENVELOPE  ·  AHDSR").font(.bronzeUI(9)).tracking(1.5).foregroundStyle(.white.opacity(0.4))
                    .padding(.leading, pad).padding(.top, 8)
            }
        }
        .background(
            RoundedRectangle(cornerRadius: 16).fill(LinearGradient(colors: [Color(bronzeHex: 0x10131a), Color(bronzeHex: 0x05070a)], startPoint: .top, endPoint: .bottom))
        )
        .overlay(RoundedRectangle(cornerRadius: 16).stroke(Color.white.opacity(0.08), lineWidth: 1))
        .clipShape(RoundedRectangle(cornerRadius: 16))
        // Desenho pela GPU: degradês e o brilho da curva na CPU pesavam a cada passo do knob.
        .drawingGroup()
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Curva do envelope")
    }
}

// MARK: - Visual de estúdio (Pads/FX, presets, transporte)

/// Painel escuro com degradê e borda fina, o mesmo fundo do Organ e dos efeitos.
struct BronzeStudioPanel: ViewModifier {
    var radius: CGFloat = 16
    func body(content: Content) -> some View {
        content
            .background(LinearGradient(colors: [Color(bronzeHex: 0x171b24), Color(bronzeHex: 0x0b0d12)], startPoint: .top, endPoint: .bottom))
            .clipShape(RoundedRectangle(cornerRadius: radius, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: radius, style: .continuous).stroke(Color.white.opacity(0.06), lineWidth: 1).allowsHitTesting(false))
    }
}

/// Título de seção: LED na cor da seção e o nome em caixa alta espaçada.
struct BronzeSectionTitle: View {
    let title: String
    let tint: Color
    var size: CGFloat = 11
    var body: some View {
        HStack(spacing: 6) {
            Circle().fill(tint).frame(width: 6, height: 6).shadow(color: tint, radius: 4)
            Text(title.uppercased()).font(.bronzeUI(size)).tracking(1.6)
                .foregroundStyle(.white.opacity(0.65)).lineLimit(1).minimumScaleFactor(0.6)
        }
    }
}

/// Botão de vidro: apagado fica escuro e discreto; ligado acende na própria cor, com brilho.
/// `led` põe a faixa de LED em cima (abas e seletores); `filled` acende com a cor cheia e o texto escuro;
/// `idleTint` deixa o texto apagado já na cor (botões de ação, como PANIC e os bancos).
struct BronzeGlassButtonStyle: ButtonStyle {
    var tint: Color = .bronzeLight
    var active = false
    var size: CGFloat = 12
    var radius: CGFloat = 10
    var led = false
    var filled = false
    var idleTint = false
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        let text: Color = active ? (filled ? Color.black.opacity(0.82) : .white) : (idleTint ? tint.opacity(0.9) : Color.white.opacity(0.62))
        return VStack(spacing: led ? 3 : 0) {
            if led {
                Capsule().fill(active ? tint : (idleTint ? tint.opacity(0.3) : Color.white.opacity(0.12)))
                    .frame(width: 16, height: 3)
                    .shadow(color: active ? tint : .clear, radius: 5)
            }
            configuration.label
                .font(.bronzeUI(size))
                .lineLimit(1).minimumScaleFactor(0.5)
                .foregroundStyle(text)
        }
        .padding(.horizontal, 4)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(shape.fill(active
            ? (filled ? LinearGradient(colors: [tint, tint.opacity(0.72)], startPoint: .top, endPoint: .bottom)
                      : LinearGradient(colors: [tint.opacity(0.34), tint.opacity(0.09)], startPoint: .top, endPoint: .bottom))
            : LinearGradient(colors: [Color.white.opacity(0.075), Color.white.opacity(0.02)], startPoint: .top, endPoint: .bottom)))
        .overlay(shape.stroke(active ? tint.opacity(0.8) : (idleTint ? tint.opacity(0.28) : Color.white.opacity(0.09)), lineWidth: 1))
        .shadow(color: active ? tint.opacity(0.35) : .clear, radius: 6)
        .contentShape(shape)
        .brightness(configuration.isPressed ? 0.12 : 0)
        .opacity(enabled ? 1 : 0.45)
    }
}

/// Medidor dos módulos em fogo: a chama sobe com o nível, com a ponta tremulando, o miolo
/// claro e faíscas subindo. Em silêncio a animação para (nível zero, nada a desenhar).
/// Com `tint`, a chama fica na cor do timbre do módulo; sem ela, é o fogo laranja.
struct BronzeFireMeter: View {
    let level: Double
    var rightLevel: Double? = nil
    var tint: UInt32? = nil
    /// Uma pista só, com a largura das duas: o nível é a soma L+R em mono e o clip acende
    /// se qualquer um dos lados passar de 0 dB.
    var mono = false
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    var body: some View {
        let palette = Self.palette(tint)
        let rightPeak = rightLevel ?? level
        let monoPeak = (level + rightPeak) / 2
        let left = BronzeMeterDisplay.position(peak: mono ? monoPeak : level)
        let right = BronzeMeterDisplay.position(peak: mono ? monoPeak : rightPeak)
        let clipLeft = level > 1, clipRight = rightPeak > 1
        TimelineView(.animation(minimumInterval: 1.0 / 30, paused: reduceMotion || (left < 0.002 && right < 0.002))) { timeline in
            let time = reduceMotion ? 0 : timeline.date.timeIntervalSinceReferenceDate
            Canvas { context, size in
                if mono {
                    Self.drawLane(context, rect: CGRect(origin: .zero, size: size), fill: left, palette: palette,
                                  clipping: clipLeft || clipRight, time: time)
                    return
                }
                let laneWidth = max(1, (size.width - 1) / 2)
                for lane in 0..<2 {
                    let rect = CGRect(x: CGFloat(lane) * (laneWidth + 1), y: 0, width: laneWidth, height: size.height)
                    Self.drawLane(context, rect: rect, fill: lane == 0 ? left : right, palette: palette,
                                  clipping: lane == 0 ? clipLeft : clipRight, time: time + Double(lane) * 1.7)
                }
            }
        }
        .accessibilityHidden(true)
    }

    private struct Palette {
        let outer: Gradient, core: Gradient, glow: Color, spark: Color, lane: Color
    }

    private static let fire = Palette(
        outer: Gradient(stops: [
            .init(color: Color(bronzeHex: 0xff6a00), location: 0),
            .init(color: Color(bronzeHex: 0xff4300), location: 0.55),
            .init(color: Color(bronzeHex: 0xd61f0a), location: 1)
        ]),
        core: Gradient(stops: [
            .init(color: Color(bronzeHex: 0xfff7d1), location: 0),
            .init(color: Color(bronzeHex: 0xffd54a), location: 0.5),
            .init(color: Color(bronzeHex: 0xff9a1a), location: 1)
        ]),
        glow: Color(bronzeHex: 0xff5a00), spark: Color(bronzeHex: 0xffc04a), lane: Color(bronzeHex: 0x140705))

    /// Cor do timbre como aparece no medidor: o mesmo matiz, clareado quando é escuro.
    private static func timbre(_ tint: UInt32) -> (CGFloat, CGFloat, CGFloat) {
        var hue: CGFloat = 0, saturation: CGFloat = 0, brightness: CGFloat = 0, alpha: CGFloat = 0
        UIColor(red: CGFloat(tint >> 16 & 255) / 255, green: CGFloat(tint >> 8 & 255) / 255, blue: CGFloat(tint & 255) / 255, alpha: 1)
            .getHue(&hue, saturation: &saturation, brightness: &brightness, alpha: &alpha)
        var red: CGFloat = 0, green: CGFloat = 0, blue: CGFloat = 0
        UIColor(hue: hue, saturation: saturation, brightness: max(brightness, 0.82), alpha: 1)
            .getRed(&red, green: &green, blue: &blue, alpha: &alpha)
        return (red, green, blue)
    }

    /// A mesma cor para o medidor do Modo Lite; `amount` vai em direção ao branco (1) ou ao preto (0).
    static func shade(_ tint: UInt32, _ amount: CGFloat, toward target: CGFloat) -> CGColor {
        let (red, green, blue) = timbre(tint)
        return UIColor(red: red + (target - red) * amount, green: green + (target - green) * amount,
                       blue: blue + (target - blue) * amount, alpha: 1).cgColor
    }

    /// Chama na cor do timbre: o mesmo matiz (clareado quando a cor é escura, para a chama
    /// aparecer), com o miolo quase branco, a ponta mais funda e o fundo da pista tingido.
    private static func palette(_ tint: UInt32?) -> Palette {
        guard let tint else { return fire }
        let (red, green, blue) = timbre(tint)
        // t = quanto vai em direção ao branco (toward 1) ou ao preto (toward 0).
        func shade(_ t: CGFloat, toward target: CGFloat) -> Color {
            Color(red: Double(red + (target - red) * t), green: Double(green + (target - green) * t), blue: Double(blue + (target - blue) * t))
        }
        return Palette(
            outer: Gradient(stops: [
                .init(color: shade(0.18, toward: 1), location: 0),
                .init(color: shade(0, toward: 1), location: 0.55),
                .init(color: shade(0.3, toward: 0), location: 1)
            ]),
            core: Gradient(stops: [
                .init(color: shade(0.85, toward: 1), location: 0),
                .init(color: shade(0.5, toward: 1), location: 0.5),
                .init(color: shade(0.15, toward: 1), location: 1)
            ]),
            glow: shade(0, toward: 1), spark: shade(0.45, toward: 1), lane: shade(0.92, toward: 0))
    }

    /// Ponta da chama: labaredas que sobem acima do nível e voltam.
    private static func flame(in rect: CGRect, top: CGFloat, amplitude: CGFloat, time: Double, phase: Double) -> Path {
        Path { path in
            path.move(to: CGPoint(x: rect.minX, y: rect.maxY))
            let steps = 8
            for step in 0...steps {
                let u = Double(step) / Double(steps)
                let tongue = max(0, sin(time * 8.3 + u * 7 + phase)) * 0.6 + max(0, sin(time * 12.7 + u * 11 + phase * 2)) * 0.4
                let edge = 1 - abs(u - 0.5) * 1.2
                path.addLine(to: CGPoint(x: rect.minX + CGFloat(u) * rect.width, y: top - amplitude * CGFloat(tongue * edge)))
            }
            path.addLine(to: CGPoint(x: rect.maxX, y: rect.maxY))
            path.closeSubpath()
        }
    }

    private static func drawLane(_ context: GraphicsContext, rect: CGRect, fill: Double, palette: Palette, clipping: Bool, time: Double) {
        let lanePath = Path(roundedRect: rect, cornerRadius: rect.width / 2)
        context.fill(lanePath, with: .color(palette.lane))
        if fill > 0.002 {
            let height = rect.height * CGFloat(min(1, fill))
            let top = rect.maxY - height
            let amplitude = min(14, max(2, height * 0.16))
            let outerFlame = flame(in: rect, top: top, amplitude: amplitude, time: time, phase: 0)
            var glow = context
            glow.addFilter(.blur(radius: 3))
            glow.fill(outerFlame, with: .color(palette.glow.opacity(0.55)))
            var lane = context
            lane.clip(to: lanePath)
            lane.fill(outerFlame, with: .linearGradient(palette.outer, startPoint: CGPoint(x: rect.midX, y: rect.maxY),
                                                        endPoint: CGPoint(x: rect.midX, y: top - amplitude)))
            // Miolo claro, mais estreito e mais baixo.
            let coreRect = rect.insetBy(dx: rect.width * 0.22, dy: 0)
            let coreTop = top + height * 0.28
            let coreFlame = flame(in: coreRect, top: coreTop, amplitude: amplitude * 0.8, time: time, phase: 2.1)
            lane.fill(coreFlame, with: .linearGradient(palette.core, startPoint: CGPoint(x: rect.midX, y: rect.maxY),
                                                       endPoint: CGPoint(x: rect.midX, y: coreTop - amplitude)))
            // Faíscas subindo acima da chama.
            if fill > 0.12 {
                for spark in 0..<3 {
                    let progress = (time * 0.9 + Double(spark) / 3).truncatingRemainder(dividingBy: 1)
                    let y = top - amplitude - CGFloat(progress) * min(36, rect.height * 0.25)
                    let x = rect.midX + CGFloat(sin(time * 3.1 + Double(spark) * 2.3)) * rect.width * 0.3
                    let radius = max(0.6, rect.width * 0.12)
                    lane.fill(Path(ellipseIn: CGRect(x: x - radius, y: y - radius, width: radius * 2, height: radius * 2)),
                              with: .color(palette.spark.opacity((1 - progress) * 0.9)))
                }
            }
            // Passou de 0 dB: a ponta fica branca.
            if clipping {
                lane.fill(Path(CGRect(x: rect.minX, y: rect.minY, width: rect.width, height: 4)), with: .color(.white.opacity(0.95)))
            }
        }
        context.stroke(lanePath, with: .color(.black.opacity(0.7)), lineWidth: 0.5)
    }
}
