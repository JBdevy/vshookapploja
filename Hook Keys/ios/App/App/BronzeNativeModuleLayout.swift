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
    private var compact: Bool { size.height < 480 }
    private var rotaryHeight: CGFloat { compact ? 68 : 124 }
    private var viewportHeight: CGFloat { size.height + 80 }
    private var drawbarsHeight: CGFloat {
        let available = max(80, size.height - rotaryHeight - 34)
        // No Mac os drawbars ocupam toda a altura que sobra na janela.
        if compact || BronzePlayerLayout.runsOnMac { return available }
        return min(available, min(470, max(150, viewportHeight * 0.52)))
    }
    private var rotary: BronzeOrganRotary { model.organRotary }
    var body: some View {
        VStack(spacing: 2) {
            HStack(spacing: 5) {
                VStack(spacing: 8) {
                    HStack {
                        speedButton("Brake", speed: 0)
                        speedButton("Slow", speed: 1)
                    }
                    HStack {
                        speedButton("Fast", speed: 2)
                        Button("Gabinet") { model.toggleOrganCabinet() }
                            .buttonStyle(BronzeDeckButtonStyle(palette: model.organCabinetEnabled ? .green : .grey, selected: model.organCabinetEnabled))
                    }
                }.frame(maxWidth: .infinity).frame(height: compact ? 48 : 74)
                rotaryKnob("Slow", definition: .init("Slow", 0.2, 2, 1.2, .hertz), key: \.slowHz, tint: .yellow)
                rotaryKnob("Fast", definition: .init("Fast", 2, 10, 10, .hertz), key: \.fastHz, tint: .orange)
                rotaryKnob("Acceleration", definition: .init("Acceleration", 100, 10000, 1200, .milliseconds), key: \.rampSeconds, tint: .purple, multiplier: 1000)
                rotaryKnob("Depth", definition: .init("Depth", 0, 1, 1, .percent), key: \.depth, tint: .mint)
            }.padding(compact ? 4 : 10).frame(height: rotaryHeight).background(.black.opacity(0.55)).clipShape(RoundedRectangle(cornerRadius: 10))
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(Color.green.opacity(0.5)))
            HStack(spacing: min(3, max(1, size.width * 0.0015))) {
                ForEach(0..<9, id: \.self) { index in
                    BronzeOrganDrawbar(index: index, value: Binding(get: { model.organDrawbars[index] }, set: { model.setOrganDrawbar(index, normalized: $0) }), compact: compact, viewportHeight: viewportHeight)
                }
            }.frame(height: max(60, drawbarsHeight - (compact ? 6 : 18)))
                .padding(compact ? 3 : 9).frame(maxWidth: BronzePlayerLayout.runsOnMac ? .infinity : 760)
                .background(Color.black.opacity(0.7)).clipShape(RoundedRectangle(cornerRadius: 9))
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .center)
        }.padding(6).background(BronzeTheme.surface)
            .clipShape(RoundedRectangle(cornerRadius: 14))
            .frame(maxWidth: .infinity)
    }
    private func speedButton(_ title: String, speed: Int) -> some View {
        Button(title) { var next = rotary; next.speed = speed; model.setOrganRotary(next) }
            .buttonStyle(BronzeDeckButtonStyle(palette: rotary.speed == speed ? .green : .grey, selected: rotary.speed == speed))
            .accessibilityAddTraits(rotary.speed == speed ? .isSelected : [])
            .accessibilityIdentifier("bronze.organ.speed.\(speed)")
    }
    private func rotaryKnob(_ title: String, definition: BronzeProcessorParameter, key: WritableKeyPath<BronzeOrganRotary, Double>, tint: Color, multiplier: Double = 1) -> some View {
        VStack(spacing: 2) {
            Text(title).font(.bronzeUI(compact ? 10 : 12)).lineLimit(1).minimumScaleFactor(0.7)
            BronzeDial(value: Binding(get: { definition.normalized(rotary[keyPath: key] * multiplier) }, set: { value in
                var next = rotary; next[keyPath: key] = definition.value(value) / multiplier; model.setOrganRotary(next)
            }), tint: tint, label: title, definition: definition).modifier(BronzeConfigLearn(model: model, target: "rotaryParam:0:\(title)")).frame(width: compact ? 30 : 58, height: compact ? 30 : 58)
            Text(definition.text(rotary[keyPath: key] * multiplier)).font(.bronzeUI(compact ? 10 : 12)).foregroundStyle(Color.bronzeLight)
        }.frame(maxWidth: .infinity).padding(compact ? 2 : 8).background(.black.opacity(0.35))
            .overlay(RoundedRectangle(cornerRadius: 3).stroke(Color.green.opacity(0.3)))
    }
}

struct BronzeOrganDrawbar: View {
    let index: Int
    @Binding var value: Double
    var compact = false
    var viewportHeight: CGFloat = 768
    private var tint: Color { index < 2 ? Color(bronzeHex: 0x7a1f1f) : [4, 6, 7].contains(index) ? Color(bronzeHex: 0x17161a) : Color(bronzeHex: 0xc7c7c7) }
    var body: some View {
        VStack(spacing: 3) {
            Text(["16", "5⅓", "8", "4", "2⅔", "2", "1⅗", "1⅓", "1"][index]).font(.bronzeUI(compact ? 7 : 12)).foregroundStyle(Color(bronzeHex: 0xf6e6d2))
            GeometryReader { proxy in
                let handle = min(proxy.size.height * 0.5, compact ? min(34, max(22, viewportHeight * 0.042)) : min(86, max(52, viewportHeight * 0.095)))
                let travel = max(1, proxy.size.height - handle)
                let position = min(1, max(0, value))
                let ledSize = min(max(3, (proxy.size.height - 30) / 16), compact ? min(7, max(5, viewportHeight * 0.01)) : min(17, max(12, viewportHeight * 0.019)))
                let trackWidth = max(12, (proxy.size.width - ledSize - 5) * 0.74)
                HStack(spacing: 5) {
                    ZStack(alignment: .top) {
                        Rectangle().fill(Color.white.opacity(0.14)).frame(width: trackWidth * 0.12)
                        VStack(spacing: 0) {
                            ForEach((1...8).reversed(), id: \.self) { stage in
                                Text("\(stage)").font(.bronzeUI(compact ? 6 : 9))
                                    .foregroundStyle(Color(bronzeHex: 0xff9e2e))
                                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                            }
                        }.frame(width: trackWidth, height: travel)
                            .background {
                                HStack(spacing: 0) {
                                    Color(bronzeHex: 0xe8e2d6).frame(width: trackWidth * 0.2)
                                    Color(bronzeHex: 0x0a0a0a)
                                    Color(bronzeHex: 0xe8e2d6).frame(width: trackWidth * 0.2)
                                }
                            }
                            .mask(alignment: .top) { Rectangle().frame(height: position * travel) }
                        BronzeDrawbarGrip().fill(tint)
                            .frame(width: trackWidth, height: handle)
                            .overlay(alignment: .top) { Color.white.opacity(0.55).frame(height: 1) }
                            .overlay { ([4, 6, 7].contains(index) ? Color.white.opacity(0.22) : Color.black.opacity(0.35)).frame(width: trackWidth * 0.7, height: 2) }
                            .shadow(color: .black.opacity(0.55), radius: 3, y: 3)
                            .offset(y: position * travel)
                    }.frame(maxWidth: .infinity, maxHeight: .infinity).clipped()
                    VStack(spacing: 2) {
                        ForEach(0..<16, id: \.self) { segment in
                            let lit = Double(segment) < (position * 8).rounded() * 2
                            RoundedRectangle(cornerRadius: 2)
                                .fill(RadialGradient(colors: lit
                                    ? [Color(bronzeHex: 0xd4ffb0), Color(bronzeHex: 0x6de23a)]
                                    : [Color(bronzeHex: 0x10151f), Color(bronzeHex: 0x10151f)],
                                    center: .center, startRadius: 0, endRadius: ledSize * 0.7))
                                .frame(width: ledSize, height: ledSize)
                                .shadow(color: lit ? Color.green.opacity(0.65) : .clear, radius: 2)
                        }
                    }.frame(width: ledSize, height: proxy.size.height)
                }.contentShape(Rectangle()).gesture(DragGesture(minimumDistance: 0).onChanged { gesture in
                    let position = Double((gesture.location.y - handle / 2) / max(1, proxy.size.height - handle))
                    value = (min(1, max(0, position)) * 8).rounded() / 8
                })
            }
            Text("\(Int((value * 8).rounded()))").font(.bronzeUI(compact ? 7 : 11)).foregroundStyle(Color(bronzeHex: 0xffb45c))
        }.accessibilityElement().accessibilityLabel("Drawbar \(index + 1)").accessibilityValue("\(Int((value * 8).rounded())) de 8")
            .accessibilityAdjustableAction { direction in value = min(1, max(0, value + (direction == .increment ? 0.125 : -0.125))) }
    }
}

private struct BronzeDrawbarGrip: Shape {
    func path(in rect: CGRect) -> Path {
        let top: CGFloat = min(3, rect.width / 2)
        let bottomX = rect.width * 0.3, bottomY = rect.height * 0.24
        return Path { path in
            path.move(to: CGPoint(x: top, y: 0))
            path.addLine(to: CGPoint(x: rect.width - top, y: 0))
            path.addQuadCurve(to: CGPoint(x: rect.width, y: top), control: CGPoint(x: rect.width, y: 0))
            path.addLine(to: CGPoint(x: rect.width, y: rect.height - bottomY))
            path.addQuadCurve(to: CGPoint(x: rect.width - bottomX, y: rect.height), control: CGPoint(x: rect.width, y: rect.height))
            path.addLine(to: CGPoint(x: bottomX, y: rect.height))
            path.addQuadCurve(to: CGPoint(x: 0, y: rect.height - bottomY), control: CGPoint(x: 0, y: rect.height))
            path.addLine(to: CGPoint(x: 0, y: top))
            path.addQuadCurve(to: CGPoint(x: top, y: 0), control: .zero)
            path.closeSubpath()
        }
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
        VStack(spacing: 2) {
            if index != 7 {
                HStack(spacing: 2) {
                    envelope(.attack, color: .pink)
                    envelope(.release, color: .orange)
                    envelope(.hold, color: .green)
                    envelope(.decay, color: .purple)
                    // Nos quatro primeiros módulos o Sustain sobe para cá, com seu contorno.
                    if pianoRow { envelope(.sustain, color: .cyan) }
                }
            }
            GeometryReader { row in
                let columns: CGFloat = index == 7 ? 3 : pianoRow ? 5 : 4
                let width = max(1, (row.size.width - (columns - 1) * 2) / columns)
                HStack(spacing: 2) {
                    if pianoRow {
                        // Tuner (desafina -12...+12 st); o Low Cut divide um cartão largo com o Cutoff.
                        BronzeParameterCard(title: "Tuner", text: BronzeModulePerformance.tuningText(config.tuningValue), value: Binding(
                            get: { (config.tuningValue + 12) / 24 },
                            set: { n in var v = config; v.setTuning(n * 24 - 12); model.setPerformance(v, moduleIndex: index) }),
                            tint: .yellow, border: .yellow, definition: BronzeModulePerformance.tuningDefinition, step: 1.0 / 2400)
                            .frame(width: width).accessibilityIdentifier("bronze.module.\(index).tuner")
                    } else if index != 7 { envelope(.sustain, color: .cyan).frame(width: width) }
                    if index == 6 {
                        BronzeModuleModulationCard(model: model, index: index).frame(width: width * 2 + 2)
                    } else {
                        if pianoRow {
                            // Low Cut e Cutoff num cartão só, com a largura de dois.
                            HStack(spacing: 0) {
                                BronzeParameterCard(title: "Low Cut", text: BronzeModulePerformance.lowCutText(config.lowCut), value: Binding(
                                    get: { BronzeModulePerformance.lowCutDefinition.normalized(config.lowCut) },
                                    set: { n in var v = config; v.setLowCut(BronzeModulePerformance.lowCutDefinition.value(n)); model.setPerformance(v, moduleIndex: index) }),
                                    tint: .cyan, definition: BronzeModulePerformance.lowCutDefinition)
                                    .accessibilityIdentifier("bronze.module.\(index).lowCut")
                                cutoffCard(border: .clear)
                            }
                            .frame(width: width * 2 + 2)
                            .background(BronzeTheme.configurationField).clipShape(RoundedRectangle(cornerRadius: 4))
                            .overlay(RoundedRectangle(cornerRadius: 4).stroke(Color.cyan.opacity(0.6), lineWidth: 1).allowsHitTesting(false))
                        } else {
                            cutoffCard(border: .cyan).frame(width: width)
                        }
                        // Limite Velocity: slider vertical com topo e piso; fora da faixa a tecla não toca.
                        BronzeVelocityRangeCard(low: model.modulePerformance[index].velocityFloor,
                                                high: model.modulePerformance[index].velocityIgnoreAbove) { low, high in
                            var v = model.modulePerformance[index]; v.setVelocityRange(low: low, high: high); model.setPerformance(v, moduleIndex: index)
                        }
                        .frame(width: width).modifier(BronzeConfigLearn(model: model, target: "performance:\(index):velocity"))
                        .accessibilityIdentifier("bronze.module.\(index).velocityRange")
                    }
                    // O limiter -0.1 dBFS do Gain fica sempre ligado (menos no Órgão).
                    BronzeParameterCard(title: "Gain", text: BronzeToneParameter.gain.definition.text(model.moduleTones[index][.gain]), value: Binding(
                        get: { BronzeToneParameter.gain.definition.normalized(model.moduleTones[index][.gain]) },
                        set: { n in var t = model.moduleTones[index]; t[.gain] = BronzeToneParameter.gain.definition.value(n); model.setTone(t, moduleIndex: index) }), tint: .orange, border: .purple, definition: BronzeToneParameter.gain.definition).frame(width: width).modifier(BronzeConfigLearn(model: model, target: "tone:\(index):\(BronzeToneParameter.gain.index)"))
                }
            }
        }
    }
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
                    .bronzeTapHold(tap: { edit { $0.rePedaling = $0.rePedalingOn ? false : nil } }, hold: {})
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
                    Text(["Soft", "Middle", "Hard", "Fixed", "User"][min(4, max(0, config.velocityMode ?? 4))]).font(.bronzeUI(9))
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
        configuration.label.font(.bronzeUI(10)).lineLimit(1).minimumScaleFactor(0.65).foregroundStyle(.white)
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
        content.padding(8)
            .background(LinearGradient(colors: [Color(bronzeHex: fill), Color(bronzeHex: 0x100b10)], startPoint: .topLeading, endPoint: .bottomTrailing))
            .clipShape(RoundedRectangle(cornerRadius: 12))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(tint.opacity(0.7), lineWidth: 1.5))
    }
}
/// Limite Velocity: um slider vertical com duas alças. A de cima é o topo (acima dele a tecla não toca) e a
/// de baixo é o piso (abaixo dele a tecla também não toca). Arrastar perto de uma alça move essa alça.
struct BronzeVelocityRangeCard: View {
    let low: Int
    let high: Int
    let change: (Int, Int) -> Void
    @State private var dragging: Bool?  // true = topo, false = piso
    @Environment(\.bronzeLearnAction) private var learn
    private let tint = Color(bronzeHex: 0x9d8cff)

    var body: some View {
        GeometryReader { g in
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
                        .gesture(DragGesture(minimumDistance: 0).onChanged { gesture in
                            let value = Int((127 * (1 - (gesture.location.y - thumb / 2) / travel)).rounded())
                            let clamped = min(127, max(0, value))
                            // Primeiro toque escolhe a alça mais perto; empatadas, a de cima se o dedo está acima.
                            if dragging == nil {
                                let toTop = abs(gesture.startLocation.y - y(high)), toBottom = abs(gesture.startLocation.y - y(low))
                                dragging = toTop == toBottom ? gesture.startLocation.y <= y(high) : toTop < toBottom
                            }
                            if dragging == true { change(low, max(clamped, low)) }
                            else { change(min(clamped, high), high) }
                        }.onEnded { _ in dragging = nil })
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
            .background(BronzeTheme.configurationField)
            .clipShape(RoundedRectangle(cornerRadius: 4))
            .overlay(RoundedRectangle(cornerRadius: 4).stroke(Color.purple.opacity(0.6), lineWidth: 1))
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
    let text: String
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
                BronzeParameterCard(title: title, text: text, value: $value, tint: tint, definition: definition, step: step, knobToggle: knobToggle)
                Button(topAction, action: action)
                    .buttonStyle(BronzeDeckButtonStyle(palette: topSelected.map { $0 ? .purple : .grey } ?? .cyan,
                                                       selected: topSelected ?? false, size: phone ? 9 : (BronzePlayerLayout.runsOnMac ? 14 : 12)))
                    .fixedSize(horizontal: phone, vertical: false)
                    .frame(width: phone ? nil : max(70, g.size.width * 0.4), height: phone ? 24 : min(40, max(28, g.size.height * 0.26)))
                    .accessibilityAddTraits(topSelected == true ? .isSelected : [])
            }
            .padding(.trailing, phone ? 5 : 8)
            .frame(width: g.size.width, height: g.size.height)
        }
        .background(BronzeTheme.configurationField)
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(border.opacity(0.6), lineWidth: 1))
    }

    private var stackedLayout: some View {
        GeometryReader { g in
            let small = g.size.height < 120
            let labelSize: CGFloat = expanded ? min(22, max(10, g.size.width / 8), max(10, g.size.height / 9)) : (small ? 9 : 12)
            let reservedHeight: CGFloat = expanded ? labelSize * 3 + 12 : (topAction == nil ? 36 : 48)
            let dial = max(1, min(expanded ? 180 : 70, g.size.height - reservedHeight, g.size.width - 16))
            VStack(spacing: 2) {
                if let topAction, let action {
                    Button(topAction, action: action)
                        .buttonStyle(BronzeDeckButtonStyle(palette: topSelected.map { $0 ? .purple : .grey } ?? .cyan,
                                                           selected: topSelected ?? false, size: 10))
                        .frame(height: small ? 22 : 28)
                        .accessibilityAddTraits(topSelected == true ? .isSelected : [])
                } else {
                    Text(title).font(.bronzeUI(labelSize)).foregroundStyle(.white.opacity(0.8)).lineLimit(1).minimumScaleFactor(0.6)
                }
                Spacer(minLength: 0)
                BronzeDial(value: $value, tint: tint, label: title, displayValue: text, definition: definition, step: step, toggle: knobToggle).frame(width: dial, height: dial)
                Spacer(minLength: 0)
                Text(text).font(.bronzeUI(labelSize - 1)).foregroundStyle(Color.bronzeLight).lineLimit(1).minimumScaleFactor(0.7)
            }.padding(5).frame(width: g.size.width, height: g.size.height)
                .background(BronzeTheme.configurationField)
                .clipShape(RoundedRectangle(cornerRadius: 4))
                .overlay(RoundedRectangle(cornerRadius: 4).stroke(border.opacity(0.6), lineWidth: 1))
        }
    }
}


