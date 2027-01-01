import SwiftUI

struct BronzeLibraryUnlockView: View {
    @ObservedObject var account: BronzeNativeAccount
    @Environment(\.dismiss) private var dismiss
    @State private var email = ""
    @State private var cpf = ""
    @State private var submitting = false
    @State private var message = ""
    /// After a successful unlock the terms replace the form until they are accepted.
    @State private var termsLimit: Int?

    static func termsText(limit: Int) -> String {
        "Para evitar compartilhamentos, a biblioteca pode ser desbloqueada em dispositivos diferentes no máximo \(limit) vezes por mês.\n\n"
        + "Não compartilhe sua compra: ela é única e para o seu uso. Caso sejam feitos muitos desbloqueios em um curto espaço de tempo, "
        + "seu acesso poderá ser bloqueado e você terá que entrar em contato com o suporte ReiVsOficial no Instagram."
    }

    var body: some View {
        Group { content }.bronzePhoneKeyboard().bronzePortraitWhileShown()
    }

    @ViewBuilder private var content: some View {
        if let termsLimit {
            BronzeNativeModal(title: "Biblioteca desbloqueada", canDismiss: false, scrollable: false, solidBlack: true) {
                VStack(alignment: .leading, spacing: 14) {
                    Text(Self.termsText(limit: termsLimit)).fixedSize(horizontal: false, vertical: true)
                    Button("Aceitar os termos") { dismiss() }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: 42)
                        .accessibilityIdentifier("bronze.library.acceptTerms")
                }.frame(maxWidth: 440, maxHeight: .infinity, alignment: .top)
            }.frame(idealWidth: 460, idealHeight: 320)
        } else {
            unlockForm
        }
    }

    private var unlockForm: some View {
        BronzeNativeModal(title: "Desbloquear biblioteca", canDismiss: !submitting, scrollable: false, solidBlack: true) {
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
            }.frame(maxWidth: 440, maxHeight: .infinity, alignment: .top)
        }.frame(idealWidth: 460, idealHeight: 320)
    }

    private func activate() {
        submitting = true
        message = ""
        Task {
            defer { submitting = false }
            do {
                let limit = try await account.unlockLibrary(email: email, cpf: cpf)
                termsLimit = limit ?? 6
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
    let sections: [BronzeLibraryFolder.Section]
    var columns = 4
    /// Aba Biblioteca do Vocoder: o timbre entra como som dele.
    var vocoder = false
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
                model.selectUserSoundFont(font, moduleIndex: moduleIndex, catalogSound: sound, vocoder: vocoder)
            } else {
                preview(sound)
            }
        }
    }
    private var sounds: [BronzeCatalogSound] { sections.flatMap(\.sounds) }

    private func tile(_ sound: BronzeCatalogSound, current: String?, percent: Int?) -> BronzeTile {
        let font = model.catalogFont(sound.id)
        let locked = !account.canAccess(sound)
        var tile = BronzeTile(id: sound.id, title: sound.name, color: sound.color)
        tile.identifier = "bronze.library.sound.\(sound.id)"
        tile.enabled = !(locked && account.storeOperationInProgress)
        tile.highlighted = model.downloadedSoundID == sound.id
        if locked {
            tile.status = "🔒 Comprar biblioteca"; tile.statusColor = 0xffffffff
        } else if model.catalogDownloadID == sound.id {
            tile.progress = Double(percent ?? 0) / 100
            tile.status = model.catalogDownloadInstalling ? "Salvando…" : percent.map { "\($0)%" } ?? "Baixando…"
            tile.statusColor = 0xffffffff
        } else {
            tile.status = model.catalogDownloadQueued(sound.id) ? "Aguardando" : font == nil ? "Baixar" : "No dispositivo"
            tile.statusColor = font == nil ? 0xffffffb3 : 0x8dffb4ff
        }
        tile.current = !locked && font != nil && font?.id == current
        return tile
    }

    var body: some View {
        if sections.isEmpty {
            Text("Nenhum timbre nesta categoria.").foregroundStyle(.secondary).padding(20)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        } else {
            let current = model.soundFont(forModule: moduleIndex)?.id
            BronzeLiveContent(source: model.catalogDownloadPercent) { percent in
            BronzeTileGrid(
                sections: sections.map { section in
                    BronzeTileSection(id: section.id, name: section.name, tiles: section.sounds.map { tile($0, current: current, percent: percent) })
                },
                // Abre já no timbre que está no módulo.
                initial: model.catalogSound(forModule: moduleIndex)?.id,
                columns: columns,
                tap: { id in
                    guard let sound = sounds.first(where: { $0.id == id }) else { return }
                    openSound(sound, font: model.catalogFont(id), locked: !account.canAccess(sound))
                },
                hold: { id in
                    guard let sound = sounds.first(where: { $0.id == id }) else { return }
                    if account.canAccess(sound) { preview(sound) } else { purchase(sound) }
                })
            }
                .accessibilityIdentifier("bronze.library.grid")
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
    @ObservedObject private var progress: BronzeLiveValue<BronzeDownloadProgress>
    init(model: BronzeNativeAppModel) {
        self.model = model
        self.progress = model.catalogDownloadLive
    }
    var body: some View {
        VStack(spacing: 4) {
            HStack(spacing: 8) {
                Text(model.catalogDownloadName ?? "Download").lineLimit(1)
                Spacer(minLength: 0)
                Text(model.catalogDownloadInstalling ? "Salvando…" : progress.value.fraction.map { "\(Int($0 * 100))%" } ?? "Baixando…")
                Button("Cancelar") { model.cancelCatalogDownload() }.foregroundStyle(Color.bronzeLight)
            }.font(.bronzeUI(11))
            ProgressView(value: progress.value.fraction).progressViewStyle(.linear).tint(.green)
                .accessibilityLabel("Download do timbre").accessibilityIdentifier("bronze.library.downloadProgress")
            HStack {
                Text(ByteCountFormatter.string(fromByteCount: progress.value.received, countStyle: .file) +
                     (progress.value.expected > 0 ? " / " + ByteCountFormatter.string(fromByteCount: progress.value.expected, countStyle: .file) : ""))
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
