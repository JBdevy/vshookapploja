import SwiftUI

struct BronzeLibraryUnlockView: View {
    @ObservedObject var account: BronzeNativeAccount
    @Environment(\.dismiss) private var dismiss
    @State private var email = ""
    @State private var cpf = ""
    @State private var submitting = false
    @State private var message = ""

    var body: some View {
        BronzeNativeModal(title: "Desbloquear biblioteca", canDismiss: !submitting) {
            VStack(alignment: .leading, spacing: 12) {
                Text("Use o e-mail e o CPF da sua compra ou cadastro.").foregroundStyle(.secondary)
                VStack(alignment: .leading, spacing: 5) {
                    Text("E-mail")
                    TextField("E-mail cadastrado", text: $email)
                        .keyboardType(.emailAddress).textContentType(.emailAddress)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                        .textFieldStyle(BronzeNativeFieldStyle()).accessibilityIdentifier("bronze.library.email")
                }
                VStack(alignment: .leading, spacing: 5) {
                    Text("CPF")
                    TextField("11 dígitos", text: $cpf)
                        .keyboardType(.numbersAndPunctuation).autocorrectionDisabled()
                        .textFieldStyle(BronzeNativeFieldStyle()).accessibilityIdentifier("bronze.library.cpf")
                }
                if !message.isEmpty { Text(message).foregroundStyle(.orange) }
                Button(submitting ? "Validando…" : "Desbloquear", action: activate)
                    .buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: 42)
                    .disabled(submitting || email.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty ||
                              cpf.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            }.frame(maxWidth: 440)
        }.frame(idealWidth: 460, idealHeight: 320)
    }

    private func activate() {
        submitting = true
        message = ""
        Task {
            defer { submitting = false }
            do {
                try await account.unlockLibrary(email: email, cpf: cpf)
                dismiss()
            } catch {
                message = (error as? BronzeAPIError)?.localizedDescription ?? "Não foi possível conectar. Tente novamente."
            }
        }
    }
}

struct BronzeNativeCatalogList: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let moduleIndex: Int
    let sounds: [BronzeCatalogSound]
    let preview: (BronzeCatalogSound) -> Void
    let purchase: (BronzeCatalogSound) -> Void
    let selected: () -> Void

    private func openSound(_ sound: BronzeCatalogSound, font: BronzeNativeAppModel.UserSoundFont?, locked: Bool) {
        if locked {
            purchase(sound)
        } else {
            model.clearDownloadHighlight()
            if let font {
                selected()
                model.selectUserSoundFont(font, moduleIndex: moduleIndex, catalogSound: sound)
            } else {
                preview(sound)
            }
        }
    }
    var body: some View {
        GeometryReader { geometry in
            let height: CGFloat = geometry.size.height < 300 ? 40 : 46
            ScrollView {
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4), spacing: 6) {
                    ForEach(sounds) { sound in
                        let font = model.catalogFont(sound.id)
                        let locked = !account.canAccess(sound)
                        Button { openSound(sound, font: font, locked: locked) } label: {
                            VStack(spacing: 4) {
                                Text(sound.name).font(.bronzeUI(12)).foregroundStyle(.black).lineLimit(2)
                                if locked {
                                    Label("Comprar biblioteca", systemImage: "lock.fill").font(.bronzeUI(9)).lineLimit(1)
                                } else if model.catalogDownloadID == sound.id {
                                    ProgressView(value: model.catalogDownloadProgress.fraction).progressViewStyle(.linear).tint(.white).padding(.horizontal, 8)
                                    Text(model.catalogDownloadInstalling ? "Salvando…" : model.catalogDownloadProgress.fraction.map { "\(Int($0 * 100))%" } ?? "Baixando…").font(.bronzeUI(9))
                                } else {
                                    Text(model.catalogDownloadQueued(sound.id) ? "Aguardando" : font == nil ? "Baixar" : "No dispositivo")
                                        .font(.bronzeUI(9)).foregroundStyle(font == nil ? Color.white.opacity(0.7) : Color(bronzeHex: 0x8dffb4))
                                }
                            }.foregroundStyle(.white).frame(maxWidth: .infinity).frame(height: height)
                                .modifier(BronzeCatalogSurface(color: Color(bronzeHex: sound.color)))
                                .modifier(BronzeDownloadCompletionHighlight(active: model.downloadedSoundID == sound.id, color: Color(bronzeHex: sound.color)))
                                .overlay {
                                    if !locked, let font, font.id == model.soundFont(forModule: moduleIndex)?.id {
                                        BronzePresetHighlight().allowsHitTesting(false)
                                    }
                                }
                        }.buttonStyle(.plain).accessibilityIdentifier("bronze.library.sound.\(sound.id)")
                            .bronzeTapHold(tap: { openSound(sound, font: font, locked: locked) },
                                           hold: { if locked { purchase(sound) } else { preview(sound) } })
                            .disabled(locked && account.storeOperationInProgress)
                    }
                }
                if sounds.isEmpty { Text("Nenhum timbre nesta categoria.").foregroundStyle(.secondary).padding(20) }
            }.accessibilityIdentifier("bronze.library.grid")
        }
    }
}

private struct BronzeDownloadCompletionHighlight: ViewModifier {
    let active: Bool
    let color: Color
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @ViewBuilder func body(content: Content) -> some View {
        if active {
            TimelineView(.animation(minimumInterval: 1.0 / 30, paused: reduceMotion)) { context in
                let phase = context.date.timeIntervalSinceReferenceDate.truncatingRemainder(dividingBy: 0.82) / 0.82
                let pulse = reduceMotion ? 0.6 : (1 - cos(phase * .pi * 2)) / 2
                content.brightness(pulse * 0.18)
                    .overlay(BronzeTheme.buttonShape.stroke(.white.opacity(0.3 + pulse * 0.7), lineWidth: 1 + pulse).allowsHitTesting(false))
                    .shadow(color: color.opacity(0.6), radius: 2 + pulse * 5)
            }
        } else {
            content
        }
    }
}

struct BronzeNativeSoundPreview: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let sound: BronzeCatalogSound
    let select: (BronzeNativeAppModel.UserSoundFont) -> Void
    let close: () -> Void
    @Environment(\.verticalSizeClass) private var verticalSizeClass
    private var installed: Bool { model.catalogFont(sound.id) != nil }
    var body: some View {
        VStack(alignment: .leading, spacing: verticalSizeClass == .compact ? 8 : 18) {
            HStack {
                Capsule().fill(Color(bronzeHex: sound.color)).frame(width: 10, height: 46).shadow(color: Color(bronzeHex: sound.color), radius: 6)
                VStack(alignment: .leading, spacing: 4) {
                    Text(installed ? "Salvo neste dispositivo" : "Disponível para download").font(.bronzeUI(11)).foregroundStyle(.secondary)
                    Text(sound.name).font(.bronzeUI(22))
                }
                Spacer()
            }
            if let date = sound.publishedAt, let parsed = ISO8601DateFormatter().date(from: date) { Text(parsed, style: .date).font(.bronzeUI(12)).foregroundStyle(.secondary) }
            if let bytes = sound.byteSize { Text(ByteCountFormatter.string(fromByteCount: Int64(bytes), countStyle: .file)).font(.bronzeUI(14)).foregroundStyle(Color.bronzeLight) }
            HStack(spacing: 12) {
                if let font = model.catalogFont(sound.id) {
                    Button("Selecionar") { select(font) }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .green))
                        .disabled(model.loadingSoundFontModule != nil || model.isApplyingSnapshot || model.updatingEffects || model.backupBusy || model.engineState != .ready)
                        .accessibilityIdentifier("bronze.library.select")
                    Button("Apagar") { model.removeCatalogSounds([sound]) }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .red))
                        .disabled(model.catalogDownloadName != nil || model.backupBusy)
                        .accessibilityIdentifier("bronze.library.remove")
                }
                if !installed || model.catalogNeedsUpdate(sound) {
                Button(model.catalogDownloadID == sound.id ? "Baixando…" : model.catalogDownloadQueued(sound.id) ? "Na fila" : "Baixar") {
                    model.downloadCatalogSounds([sound], account: account)
                }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).disabled(model.catalogDownloadQueued(sound.id) || model.backupBusy || (installed && !model.catalogNeedsUpdate(sound)))
                }
            }.frame(height: verticalSizeClass == .compact ? 42 : 52)
            if model.catalogDownloadID == sound.id { BronzeCatalogDownloadStatus(model: model) }
            if let error = model.catalogDownloadError { Text(error).font(.bronzeUI(11)).foregroundStyle(.orange).lineLimit(3) }
            Button("Voltar", action: close).buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(height: 36)
        }
    }
}

struct BronzeCatalogSurface: ViewModifier {
    let color: Color
    func body(content: Content) -> some View {
        content.background(LinearGradient(stops: [.init(color: .white.opacity(0.24), location: 0), .init(color: .white.opacity(0.04), location: 0.42), .init(color: .black.opacity(0.62), location: 1)], startPoint: .topLeading, endPoint: .bottomTrailing).background(color))
            .clipShape(BronzeTheme.buttonShape)
            .overlay(BronzeTheme.buttonShape.stroke(color.opacity(0.8)).allowsHitTesting(false))
    }
}

struct BronzeCatalogDownloadStatus: View {
    @ObservedObject var model: BronzeNativeAppModel
    var body: some View {
        VStack(spacing: 4) {
            HStack(spacing: 8) {
                Text(model.catalogDownloadName ?? "Download").lineLimit(1)
                Spacer(minLength: 0)
                Text(model.catalogDownloadInstalling ? "Salvando…" : model.catalogDownloadProgress.fraction.map { "\(Int($0 * 100))%" } ?? "Baixando…")
                Button("Cancelar") { model.cancelCatalogDownload() }.foregroundStyle(Color.bronzeLight)
            }.font(.bronzeUI(11))
            ProgressView(value: model.catalogDownloadProgress.fraction).progressViewStyle(.linear).tint(.green)
                .accessibilityLabel("Download do timbre").accessibilityIdentifier("bronze.library.downloadProgress")
            HStack {
                Text(ByteCountFormatter.string(fromByteCount: model.catalogDownloadProgress.received, countStyle: .file) +
                     (model.catalogDownloadProgress.expected > 0 ? " / " + ByteCountFormatter.string(fromByteCount: model.catalogDownloadProgress.expected, countStyle: .file) : ""))
                Spacer(minLength: 0)
                if model.catalogDownloadTotal > 1 { Text("\(model.catalogDownloadCompleted)/\(model.catalogDownloadTotal) timbres · Total \(Int(model.catalogDownloadOverall * 100))%") }
            }.font(.bronzeUI(9)).foregroundStyle(.secondary)
            if model.catalogDownloadTotal > 1 {
                ProgressView(value: model.catalogDownloadOverall).progressViewStyle(.linear).tint(.bronze)
                    .accessibilityLabel("Download de toda a biblioteca").accessibilityIdentifier("bronze.library.downloadAllProgress")
            }
        }
    }
}
