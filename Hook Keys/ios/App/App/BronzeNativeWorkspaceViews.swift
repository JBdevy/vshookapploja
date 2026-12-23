import SwiftUI
import UniformTypeIdentifiers
import UIKit

struct BronzeNativeDocumentExport: UIViewControllerRepresentable {
    let url: URL
    let finished: () -> Void
    func makeCoordinator() -> Coordinator { Coordinator(finished) }
    func makeUIViewController(context: Context) -> UIDocumentPickerViewController {
        let picker = UIDocumentPickerViewController(forExporting: [url], asCopy: true)
        picker.delegate = context.coordinator
        return picker
    }
    func updateUIViewController(_ controller: UIDocumentPickerViewController, context: Context) {}
    final class Coordinator: NSObject, UIDocumentPickerDelegate {
        let finished: () -> Void
        init(_ finished: @escaping () -> Void) { self.finished = finished }
        func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) { finished() }
        func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) { finished() }
    }
}

struct BronzeNativeBackupPanel: View {
    @ObservedObject var model: BronzeNativeAppModel
    let account: BronzeNativeAccount
    var body: some View {
        BronzeNativeModal(title: "Backup Bronze Keys", canDismiss: !model.backupBusy) {
            BronzeBackupControls(model: model, account: account, height: 46)
        }.interactiveDismissDisabled(model.backupBusy)
    }
}

struct BronzeBackupControls: View {
    @ObservedObject var model: BronzeNativeAppModel
    let account: BronzeNativeAccount
    let height: CGFloat
    @State private var importing = false
    @State private var inspecting = false
    @State private var candidate: URL?
    @State private var explanation = ""
    @State private var confirming = false
    @State private var warningMobile = false

    var body: some View {
        VStack(spacing: 4) {
            HStack {
                Button("Exportar backup") {
                    model.backupMessage = ""
                    // Mac, iPad e tablet salvam os 10 módulos; os celulares leem só
                    // os módulos 1-4, o Organ e o Synth.
                    if BronzePlayerLayout.tenModules { warningMobile = true } else { model.exportBackup() }
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .grey))
                Button("Importar backup") { model.backupMessage = ""; importing = true }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .grey))
            }.frame(height: height)
                .disabled(model.backupBusy || inspecting || !model.persistenceAvailable || model.catalogDownloadName != nil)
            if !model.backupMessage.isEmpty {
                ScrollView { Text(model.backupMessage).font(.bronzeUI(12)).textSelection(.enabled).frame(maxWidth: .infinity) }
                    .frame(maxHeight: 38)
            }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.zip, .data]) { result in
            guard case .success(let url) = result else { return }
            inspecting = true
            Task {
                defer { inspecting = false }
                do { explanation = try await model.inspectBackup(url, account: account); candidate = url; confirming = true }
                catch { model.backupMessage = "Não foi possível ler o backup: \(error.localizedDescription)" }
            }
        }
        .alert("Exportar backup", isPresented: $warningMobile) {
            Button("Cancelar", role: .cancel) {}
            Button("Exportar") { model.exportBackup() }
        } message: {
            Text(BronzePortableBackup.exportNotice)
        }
        .alert("Importar backup?", isPresented: $confirming) {
            Button("Cancelar", role: .cancel) { candidate = nil }
            Button("Importar") { if let candidate { model.importBackup(candidate, account: account) }; candidate = nil }
        } message: { Text(explanation) }
        .sheet(item: $model.backupExport, onDismiss: { model.finishBackupExport() }) { export in
            BronzeNativeDocumentExport(url: export.url) { model.finishBackupExport() }
        }
    }
}

/// Export preset / Import preset (menu do preset) and Exportar banco / Importar banco
/// (menu do banco). The file is a ZIP with the presets and the user SF2s, without MIDI mappings.
struct BronzePresetTransferControls: View {
    @ObservedObject var model: BronzeNativeAppModel
    let target: BronzeNativeAppModel.PresetTransferTarget
    var height: CGFloat = 38
    @State private var importing = false
    @State private var inspecting = false
    @State private var candidate: URL?
    @State private var explanation = ""
    @State private var confirming = false
    @State private var warningMobile = false
    private var isBank: Bool { if case .bank = target { return true }; return false }

    var body: some View {
        VStack(spacing: 4) {
            HStack(spacing: 8) {
                Button(isBank ? "Exportar banco" : "Export preset") {
                    model.presetTransferMessage = ""
                    if BronzePlayerLayout.tenModules { warningMobile = true } else { model.exportPresetTransfer(target) }
                }.accessibilityIdentifier(isBank ? "bronze.bank.export" : "bronze.preset.export")
                Button(isBank ? "Importar banco" : "Import preset") { model.presetTransferMessage = ""; importing = true }
                    .accessibilityIdentifier(isBank ? "bronze.bank.import" : "bronze.preset.import")
                // Preset inteiro em Favorites › Presets.
                if case .preset(let index) = target {
                    Button("Salvar nos Favoritos") { model.savePresetFavorite(index) }
                        .accessibilityIdentifier("bronze.preset.favorite")
                }
            }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: height)
                .disabled(model.presetTransferBusy || inspecting || !model.persistenceAvailable || model.isApplyingSnapshot)
            if !model.presetTransferMessage.isEmpty {
                Text(model.presetTransferMessage).font(.bronzeUI(11)).foregroundStyle(.secondary)
                    .multilineTextAlignment(.center).fixedSize(horizontal: false, vertical: true)
                    .frame(maxWidth: .infinity).textSelection(.enabled)
            }
        }
        .onDisappear { if !model.presetTransferBusy { model.presetTransferMessage = "" } }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.zip, .data]) { result in
            guard case .success(let url) = result else { return }
            inspecting = true
            Task {
                defer { inspecting = false }
                do {
                    let answer = try await model.inspectPresetTransfer(url, target: target)
                    if answer.importable { explanation = answer.message; candidate = url; confirming = true }
                    else { model.presetTransferMessage = answer.message }
                } catch { model.presetTransferMessage = "Não foi possível ler o arquivo: \(error.localizedDescription)" }
            }
        }
        .alert(isBank ? "Exportar banco" : "Exportar preset", isPresented: $warningMobile) {
            Button("Cancelar", role: .cancel) {}
            Button("Exportar") { model.exportPresetTransfer(target) }
        } message: { Text(BronzePortableBackup.exportNotice) }
        .alert(isBank ? "Importar banco?" : "Importar preset?", isPresented: $confirming) {
            Button("Cancelar", role: .cancel) { candidate = nil }
            Button("Importar") { if let candidate { model.importPresetTransfer(candidate, target: target) }; candidate = nil }
        } message: { Text(explanation) }
        .sheet(item: $model.presetTransferExport, onDismiss: { model.finishPresetTransferExport() }) { export in
            BronzeNativeDocumentExport(url: export.url) { model.finishPresetTransferExport() }
        }
    }
}

struct BronzeNativeMIDIPanel: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    @State private var target = "fader:0"
    @State private var search = ""
    @State private var section = 0
    @State private var bank = 0
    @State private var item = 0
    @State private var minimumEnd = true
    private let initialTarget: String?
    init(model: BronzeNativeAppModel, initialTarget: String? = nil) {
        self.model = model; self.initialTarget = initialTarget
        if let initialTarget {
            let parts = initialTarget.split(separator: ":")
            if parts.first == "note", parts.count == 4 {
                _section = State(initialValue: Int(parts[1]) ?? 1)
                _bank = State(initialValue: Int(parts[2]) ?? 0)
                _item = State(initialValue: Int(parts[3]) ?? 0)
            } else { _target = State(initialValue: initialTarget) }
        }
    }
    private var selectedTarget: String { section == 0 ? target : "note:\(section):\(bank):\(item)" }
    private var mapping: BronzeCCMapping? { model.controlMapping(target) }
    private var locked: Bool { section == 0 && target.hasPrefix("preset-slot:") && model.midiSettings.mode == .cc91 }
    var body: some View {
        BronzeNativeModal(title: "MIDI Learn") {
            VStack(alignment: .leading, spacing: 16) {
                BronzeCompatibilityPicker(mode: Binding(get: { model.midiSettings.mode }, set: model.setCompatibility))
                    .frame(height: 40)
                Text("O modo 1 usa os valores 1 a 16 do CC 91. No Modo PC Sy os presets não vêm mapeados: use o Learn PC de cada preset e aperte no teclado o botão que vai abrir ele (banco + Program Change, não CC). No Modo Learn Note use o Learn Note de cada preset e toque a nota (pad) ou mova o CC que vai abrir ele (nota em qualquer canal menos o 10); a nota mapeada só troca o preset e não toca som.").font(.bronzeUI(12))
                Picker("Tipo", selection: $section) {
                    Text("Controles CC").tag(0); Text("Pads contínuos").tag(1); Text("FX").tag(2)
                }.pickerStyle(.segmented)
                if section == 0 {
                    TextField("Filtrar controles", text: $search)
                    Picker("Controle", selection: $target) {
                        ForEach(BronzeMIDITarget.available.filter { search.isEmpty || $0.name.localizedCaseInsensitiveContains(search) || $0.id == target }) { option in
                            Text(option.name).tag(option.id)
                        }
                    }
                    if let mapping {
                        Text("\(mapping.label) · Canal \(mapping.channel) · Dispositivo \(mapping.device)").font(.bronzeUI(12))
                        if BronzeMIDITarget.available.first(where: { $0.id == target })?.continuous == true {
                            Picker("Limite CC", selection: $minimumEnd) { Text("MÍNIMO").tag(true); Text("MÁXIMO").tag(false) }.pickerStyle(.segmented)
                            Slider(value: Binding(get: { minimumEnd ? mapping.minimum : mapping.maximum }, set: { value in
                                model.setCCRange(target, minimum: minimumEnd ? min(value, mapping.maximum) : mapping.minimum,
                                    maximum: minimumEnd ? mapping.maximum : max(value, mapping.minimum), inverted: mapping.inverted)
                            }), in: 0...1)
                            Text("Mínimo \(model.mappedControlText(target, normalized: mapping.minimum)) · Máximo \(model.mappedControlText(target, normalized: mapping.maximum))").font(.caption.monospacedDigit())
                            Toggle("Inverter", isOn: Binding(get: { mapping.inverted }, set: {
                                model.setCCRange(target, minimum: mapping.minimum, maximum: mapping.maximum, inverted: $0)
                            }))
                        }
                    }
                } else {
                    Picker("Banco", selection: $bank) {
                        ForEach(0..<(section == 1 ? 2 : 8), id: \.self) { index in
                            Text(section == 1 ? "Pad \(index + 1)" : model.workspace.fxBanks[index].name).tag(index)
                        }
                    }
                    Picker(section == 1 ? "Pad" : "Efeito", selection: $item) {
                        ForEach(0..<12, id: \.self) { Text("\($0 + 1)").tag($0) }
                    }
                    if let note = model.midiSettings.notes.first(where: { $0.kind == section && $0.bank == bank && $0.item == item }) {
                        Text("Nota \(note.note) · canal MIDI 10")
                    }
                    Text("O disparo acontece diretamente no motor C++, sem depender da tela. Uma nota pode controlar um único Pad ou FX.").font(.bronzeUI(12))
                }
                HStack {
                    Button("Learn CC / Note") { model.beginMIDILearn(selectedTarget) }.tint(locked ? .gray : .bronze)
                    Button("Clean") { model.clearMIDIMapping(selectedTarget) }.tint(locked ? .gray : .bronze)
                    if model.learningTarget != nil { Button("Cancelar Learn") { model.learningTarget = nil } }
                }
                Text(model.midiLearnMessage).font(.bronzeUI(12))
            }
            .pickerStyle(.menu).textFieldStyle(BronzeNativeFieldStyle())
        }
        .onAppear { if initialTarget != nil { model.beginMIDILearn(selectedTarget) } }
        .onChange(of: section) { _ in bank = 0; model.learningTarget = nil }
        .onChange(of: target) { _ in model.learningTarget = nil }
        .onDisappear { model.learningTarget = nil }
    }
}

struct BronzeNativePlaylistLibrary: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    @State private var importing = false
    @State private var importTarget = BronzeUserWorkspace.libraryPlaylistID
    @State private var editorStage = 0
    @State private var editorID: UUID?
    @State private var name = ""
    @State private var loop = false
    @State private var selectedTracks = Set<UUID>()
    @State private var deleteList = false
    @State private var deleteAll = false
    private var playlist: BronzeUserPlaylist? { model.selectedUserPlaylist }
    private var isAll: Bool { model.workspace.selectedPlaylist == BronzeUserWorkspace.libraryPlaylistID }
    private var isRecords: Bool { model.workspace.selectedPlaylist == BronzeUserWorkspace.myRecordPlaylistID }
    private var isLoops: Bool { model.workspace.selectedPlaylist == BronzeUserWorkspace.loopsPlaylistID }
    private var bundled: Bool { !BronzePlayerLayout.mobile && model.workspace.selectedPlaylist == nil }
    private var busy: Bool { model.importingMedia || model.loadingLoop }
    var body: some View {
        GeometryReader { g in
            let compact = g.size.height < 500
            VStack(spacing: compact ? 5 : 10) {
                Text("Playlist").font(.bronzeUI(compact ? 15 : 22)).frame(height: compact ? 20 : 30)
                HStack(spacing: compact ? 5 : 10) {
                    ScrollView {
                        LazyVStack(spacing: 5) {
                            setButton("All", id: BronzeUserWorkspace.libraryPlaylistID, height: compact ? 32 : 44)
                            Divider()
                            if !BronzePlayerLayout.mobile { setButton("Loops Gospel", id: nil, height: compact ? 32 : 44) }
                            ForEach(model.workspace.playlists) { list in
                                if BronzeUserWorkspace.isFixed(list.id) {
                                    setButton(list.name, id: list.id, height: compact ? 32 : 44)
                                } else {
                                    setButton(list.name, id: list.id, height: compact ? 32 : 44)
                                        .bronzeTapHold(tap: { model.selectPlaylist(list.id) }, hold: { edit(list) })
                                }
                            }
                        }.padding(5)
                    }.frame(width: compact ? 120 : 190).background(.black.opacity(0.2)).cornerRadius(6)
                    GeometryReader { _ in
                        ScrollView {
                            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 5), count: 4), spacing: 5) {
                                if bundled {
                                    ForEach(model.bundledLoops) { track in
                                        Button(track.name) { model.selectLoop(track) }
                                            .buttonStyle(BronzePlaylistMusicStyle(palette: track.id == 1 ? .green : track.id == 2 ? .blue : .bronze, selected: model.selectedLoop?.id == track.id))
                                            .frame(height: compact ? 44 : 56)
                                    }
                                } else {
                                    ForEach(playlist?.tracks ?? []) { track in
                                        let button = Button(track.name) { model.selectUserTrack(track.id) }
                                            .buttonStyle(BronzePlaylistMusicStyle(selected: model.selectedLoop?.trackID == track.id))
                                            .frame(height: compact ? 44 : 56)
                                        if isRecords {
                                            button.modifier(BronzeRecordingMenu(model: model, track: track))
                                        } else if isLoops {
                                            button.modifier(BronzeLoopTrackMenu(model: model, account: model.account, track: track))
                                        } else {
                                            button.contextMenu {
                                                Button(isAll ? "Apagar música da biblioteca" : "Retirar da playlist", role: .destructive) {
                                                    if isAll { model.removeLibraryTrack(track.id) }
                                                    else if let id = playlist?.id { model.removeTrack(track.id, playlistID: id) }
                                                }
                                            }
                                        }
                                    }
                                    // Loops do R2 ainda não baixados: tocar baixa (com cadeado se a biblioteca está bloqueada).
                                    if isLoops {
                                        ForEach(model.pendingCatalogLoops) { item in
                                            BronzeCatalogLoopButton(model: model, account: model.account, item: item, sidebar: false)
                                                .frame(height: compact ? 44 : 56)
                                        }
                                    }
                                }
                            }
                            if !bundled && !isLoops && playlist?.tracks.isEmpty != false {
                                Text(isAll ? "Nenhuma música adicionada." : isRecords ? "Nenhuma gravação ainda. Use o botão REC ao lado do tempo da música." : "Esta playlist ainda não possui músicas.").font(.bronzeUI(12)).foregroundStyle(.secondary).padding(20)
                            }
                        }.padding(5)
                    }.background(.black.opacity(0.2)).cornerRadius(6)
                }.disabled(busy)
                if busy { ProgressView("Adicionando músicas…").font(.bronzeUI(11)) }
                HStack(spacing: compact ? 5 : 10) {
                    Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
                    Button("Delete All") { deleteAll = true }.buttonStyle(BronzeConfigActionStyle(kind: .off)).disabled(bundled || isRecords || isLoops || playlist?.tracks.isEmpty != false)
                    Button("Add música") { importTarget = playlist?.id ?? BronzeUserWorkspace.libraryPlaylistID; importing = true }.buttonStyle(BronzeConfigActionStyle(kind: .on)).disabled(isRecords || isLoops)
                    Button("Create playlist") { editorID = nil; selectedTracks = []; name = ""; loop = false; editorStage = BronzePlayerLayout.mobile ? 2 : 1 }.buttonStyle(BronzeConfigActionStyle(kind: .reset))
                }.frame(height: compact ? 36 : 50).disabled(busy)
            }.padding(10)
            if editorStage > 0 {
                editor(compact: compact).padding(compact ? 12 : 30).frame(width: g.size.width, height: g.size.height)
                    .background(BronzeScreenBackground())
            }
        }.background(BronzeScreenBackground()).preferredColorScheme(.dark)
        .onAppear { if model.workspace.selectedPlaylist == nil { model.selectPlaylist(BronzeUserWorkspace.libraryPlaylistID) } }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.audio], allowsMultipleSelection: true) { result in
            switch result {
            case .success(let urls): model.importTracks(urls, playlistID: importTarget)
            case .failure(let error): model.controlError = error.localizedDescription
            }
        }
        .confirmationDialog("Apagar esta playlist? As músicas continuam na biblioteca All.", isPresented: $deleteList, titleVisibility: .visible) {
            Button("Apagar playlist", role: .destructive) { if let editorID { model.deletePlaylist(editorID) }; editorStage = 0; model.selectPlaylist(BronzeUserWorkspace.libraryPlaylistID) }
            Button("Cancelar", role: .cancel) {}
        }
        .confirmationDialog(isAll ? "Apagar todas as músicas da biblioteca e das playlists?" : "Retirar todas as músicas desta playlist?", isPresented: $deleteAll, titleVisibility: .visible) {
            Button("Confirmar", role: .destructive) {
                for track in playlist?.tracks ?? [] {
                    if isAll { model.removeLibraryTrack(track.id) }
                    else if let id = playlist?.id { model.removeTrack(track.id, playlistID: id) }
                }
            }
            Button("Cancelar", role: .cancel) {}
        }
        .alert("Playlist", isPresented: Binding(get: { model.controlError != nil }, set: { if !$0 { model.controlError = nil } })) {
            Button("OK") { model.controlError = nil }
        } message: { Text(model.controlError ?? "") }
    }
    private func setButton(_ title: String, id: UUID?, height: CGFloat) -> some View {
        Button(title) { model.selectPlaylist(id) }.buttonStyle(BronzeDeckButtonStyle(palette: model.workspace.selectedPlaylist == id ? .green : .grey, selected: model.workspace.selectedPlaylist == id)).frame(height: height)
    }
    private func edit(_ list: BronzeUserPlaylist) {
        editorID = list.id; name = list.name; loop = list.isLoop
        let keys = Set(list.tracks.map(\.key))
        selectedTracks = Set(model.workspace.allLibraryTracks.filter { keys.contains($0.key) }.map(\.id))
        editorStage = 2
    }
    @ViewBuilder private func editor(compact: Bool) -> some View {
        VStack(spacing: 12) {
            Text(editorID == nil ? "Nova playlist" : "Editar playlist").font(.bronzeUI(compact ? 18 : 26))
            if editorStage == 1 {
                Spacer(minLength: 0)
                Text("Escolha o tipo").font(.bronzeUI(18))
                HStack(spacing: 12) {
                    Button { loop = false; editorStage = 2 } label: { VStack(spacing: 8) { Text("Normal Playlist"); Text("Músicas na velocidade original").font(.bronzeUI(11)) } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .grey))
                    Button { loop = true; editorStage = 2 } label: { VStack(spacing: 8) { Text("Playlist de loop"); Text("Sincronizada com o BPM do Bronze Keys").font(.bronzeUI(11)) } }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .grey))
                }.frame(height: compact ? 80 : 140)
                Text("Importe arquivos em 120 BPM com edição pronta para loop.").font(.bronzeUI(11)).foregroundStyle(Color.bronzeLight)
                Spacer(minLength: 0)
            } else if editorStage == 2 {
                Spacer(minLength: 0)
                TextField("Nome da playlist", text: $name).textFieldStyle(BronzeNativeFieldStyle()).font(.bronzeUI(20))
                Spacer(minLength: 0)
            } else {
                Text(name).font(.bronzeUI(18)).foregroundStyle(Color.bronzeLight)
                if loop { Text("Importe arquivos em 120 BPM com edição pronta para loop.").font(.bronzeUI(11)) }
                ScrollView {
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 5), count: 4), spacing: 5) {
                        ForEach(model.workspace.allLibraryTracks) { track in
                            Button(track.name) { if selectedTracks.contains(track.id) { selectedTracks.remove(track.id) } else { selectedTracks.insert(track.id) } }
                                .buttonStyle(BronzePlaylistMusicStyle(selected: selectedTracks.contains(track.id)))
                                .frame(height: compact ? 44 : 56)
                        }
                    }
                    if model.workspace.allLibraryTracks.isEmpty { Text("Nenhuma música adicionada. Você pode criar a playlist vazia.").font(.bronzeUI(12)).padding(20) }
                }
            }
            HStack(spacing: 10) {
                Button(editorStage == 3 ? "Voltar" : "Cancelar") { if editorStage == 3 { editorStage = 2 } else { editorStage = 0 } }.buttonStyle(BronzeConfigActionStyle(kind: .back))
                if editorStage == 2 && editorID != nil { Button("Apagar playlist") { deleteList = true }.buttonStyle(BronzeConfigActionStyle(kind: .off)) }
                if editorStage > 1 {
                    Button(editorStage == 3 ? "Salvar" : "Continuar") {
                        if editorStage == 2 { editorStage = 3 }
                        else { model.savePlaylist(editorID, name: name, loop: loop, trackIDs: selectedTracks); editorStage = 0 }
                    }.buttonStyle(BronzeConfigActionStyle(kind: .on)).disabled(name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                }
            }.frame(height: compact ? 36 : 48)
        }
    }
}

struct BronzeNativeFXEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    let index: Int
    let bank: Int
    @State private var name: String
    @State private var color: Int
    @State private var mode: String
    @State private var release: String
    @State private var importing = false
    @State private var showMode = false
    @State private var showLearn = false
    @State private var clean = false
    @State private var renameBank = false
    @State private var bankName = ""
    init(model: BronzeNativeAppModel, initialIndex: Int = 0) {
        self.model = model
        let item = min(11, max(0, initialIndex)), bank = model.workspace.fxBank
        index = item; self.bank = bank
        let pad = model.workspace.fxBanks[bank].pads[item]
        _name = State(initialValue: pad.name); _color = State(initialValue: pad.color)
        _mode = State(initialValue: pad.triggerMode ?? "toggle")
        _release = State(initialValue: pad.gateRelease ?? "infinite")
    }
    private var pad: BronzeUserFX { model.workspace.fxBanks[bank].pads[index] }
    private var target: String { "note:2:\(bank):\(index)" }
    var body: some View {
        BronzeEditDialog(title: "\(model.workspace.fxBanks[bank].name) · Efeito \(index + 1)", height: bank == 0 ? 360 : showMode ? 570 : 460) {
            VStack(spacing: 12) {
                if bank != 0 {
                    TextField("Nome do efeito", text: $name).textFieldStyle(BronzeNativeFieldStyle())
                        .onChange(of: name) { if $0.count > 12 { name = String($0.prefix(12)) } }
                }
                Text(bank == 0 ? pad.name : name).font(.bronzeUI(19)).frame(maxWidth: .infinity).frame(height: 65)
                    .background(LinearGradient(colors: [BronzePresetPalette.colors[color], BronzePresetPalette.colors[color].opacity(0.35)], startPoint: .topLeading, endPoint: .bottomTrailing))
                    .clipShape(RoundedRectangle(cornerRadius: 8))
                HStack(spacing: 6) {
                    ForEach(0..<8, id: \.self) { item in
                        Button { color = item } label: {
                            BronzeTheme.buttonShape.fill(BronzePresetPalette.colors[item]).frame(height: 30)
                                .overlay(BronzeTheme.buttonShape.strokeBorder(color == item ? .white : .clear, lineWidth: 2))
                        }.buttonStyle(.plain).accessibilityLabel("Cor \(item + 1)")
                    }
                }
                HStack(spacing: 8) {
                    Button { showLearn = true } label: {
                        VStack(spacing: 3) {
                            Text("Learn Note")
                            Text(model.midiSettings.notes.first(where: { $0.kind == 2 && $0.bank == bank && $0.item == index }).map { "Nota \($0.note) · CH 10" } ?? "Ainda não mapeado").font(.bronzeUI(10))
                        }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .bronze))
                    Button("Clean") { clean = true }.buttonStyle(BronzeDeckButtonStyle(palette: .red)).frame(width: 90)
                }.frame(height: 46)
                if bank != 0 {
                    HStack {
                        Button("Modo · \(mode == "gate" ? "Gate" : "Toggle")") { showMode.toggle() }
                        Button("Escolher FX") { importing = true }
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: 40)
                    if showMode {
                        HStack {
                            ForEach(["toggle", "gate"], id: \.self) { value in
                                Button(value == "gate" ? "Gate" : "Toggle") { mode = value }
                                    .buttonStyle(BronzeDeckButtonStyle(palette: mode == value ? .green : .grey, selected: mode == value))
                            }
                        }.frame(height: 36)
                        if mode == "gate" {
                            HStack {
                                ForEach(["infinite", "continue-press"], id: \.self) { value in
                                    Button(value == "infinite" ? "Infinite Release" : "Continue Press") { release = value }
                                        .buttonStyle(BronzeDeckButtonStyle(palette: release == value ? .green : .grey, selected: release == value, size: 10))
                                }
                            }.frame(height: 36)
                        }
                    }
                    Text(pad.key == nil ? "Nenhum arquivo" : "Arquivo importado").font(.bronzeUI(10)).foregroundStyle(.secondary)
                    Button("Renomear banco") { bankName = model.workspace.fxBanks[bank].name; renameBank = true }.font(.bronzeUI(10))
                }
                if model.importingMedia { ProgressView("Importando…") }
            }.disabled(model.importingMedia)
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back)).disabled(model.importingMedia)
            Button("OK") {
                model.editFX(bank: bank, index: index, name: bank == 0 ? pad.name : name, gain: pad.gainDb, color: color, triggerMode: mode, gateRelease: release)
                dismiss()
            }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).disabled(model.importingMedia)
        }
        .fullScreenCover(isPresented: $showLearn) { Group { BronzeMIDILearnDialog(model: model, target: target) }.bronzePhoneMargins() }
        .alert("Limpar mapeamento?", isPresented: $clean) {
            Button("Cancelar", role: .cancel) {}
            Button("Limpar", role: .destructive) { model.clearMIDIMapping(target) }
        }
        .alert("Nome do banco", isPresented: $renameBank) {
            TextField("Nome", text: $bankName)
            Button("Cancelar", role: .cancel) {}
            Button("OK") { model.renameFXBank(bank, name: bankName) }
        }
        .interactiveDismissDisabled(model.importingMedia)
        // An imported file renames the effect: OK must not write the old name back.
        .onChange(of: pad.key) { _ in name = String(pad.name.prefix(12)) }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.audio]) { result in
            switch result {
            case .success(let url): model.importFX(url, bank: bank, index: index)
            case .failure(let error): model.controlError = error.localizedDescription
            }
        }
    }
}

private extension BronzeCatSynthCatalog.PresetColor {
    var tint: Color { Color(bronzeHex: UInt32(hex.dropFirst(), radix: 16) ?? 0xab85ff) }
}

struct BronzeSynthPresetFace: View {
    let name: String
    let color: Int
    let selected: Bool
    let size: CGFloat

    var body: some View {
        let tint = BronzeCatSynthCatalog.shared.presetColor(color).tint
        let shape = RoundedRectangle(cornerRadius: 8, style: .continuous)
        Text(name).font(.bronzeUI(size)).lineLimit(1).minimumScaleFactor(0.7)
            .foregroundStyle(.white).padding(.horizontal, 5)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(tint.opacity(0.38)).background(Color(bronzeHex: 0x18191d)).clipShape(shape)
            .overlay(shape.strokeBorder(selected ? .white : tint.opacity(0.85), lineWidth: selected ? 2.5 : 1))
    }
}

struct BronzeNativeSynthPresetEditor: View {
    @ObservedObject var model: BronzeNativeAppModel
    let index: Int
    @Environment(\.dismiss) private var dismiss
    @State private var name: String
    @State private var color: Int
    init(model: BronzeNativeAppModel, index: Int) {
        self.model = model; self.index = index
        let preset = model.workspace.synthPresets[index]
        _name = State(initialValue: preset.displayName(at: index))
        _color = State(initialValue: preset.color)
    }
    var body: some View {
        let catalog = BronzeCatSynthCatalog.shared
        BronzeEditDialog(title: "Bronze Synth · Preset \(index + 1)", height: 368) {
            VStack(alignment: .leading, spacing: 13) {
                HStack(alignment: .bottom, spacing: 12) {
                    VStack(alignment: .leading, spacing: 5) {
                        Text("Nome do preset").font(.bronzeUI(13))
                        TextField("Nome do preset", text: $name)
                            .textFieldStyle(BronzeNativeFieldStyle())
                            .accessibilityIdentifier("bronze.synth.preset.name")
                    }
                    BronzeSynthPresetFace(name: name.isEmpty ? model.workspace.synthPresets[index].displayName(at: index) : name,
                                          color: color, selected: false, size: 14)
                        .frame(maxWidth: 165).frame(height: 42)
                        .accessibilityLabel("Prévia do preset").accessibilityValue(catalog.presetColor(color).name)
                }
                HStack {
                    Text("Cor do preset").font(.bronzeUI(13))
                    Spacer()
                    Text(catalog.presetColor(color).name).font(.bronzeUI(12)).foregroundStyle(.secondary)
                }
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 43, maximum: 90), spacing: 6)], spacing: 6) {
                    ForEach(catalog.presetColors.indices, id: \.self) { i in
                        let swatch = catalog.presetColors[i]
                        Button { color = i } label: {
                            ZStack {
                                RoundedRectangle(cornerRadius: 7).fill(swatch.tint)
                                if i == color {
                                    RoundedRectangle(cornerRadius: 7).strokeBorder(.white, lineWidth: 2)
                                    Image(systemName: "checkmark").font(.system(size: 16, weight: .bold)).foregroundStyle(.black)
                                }
                            }.frame(height: 42)
                        }.buttonStyle(.plain).accessibilityLabel(swatch.name)
                            .accessibilityAddTraits(i == color ? .isSelected : [])
                            .accessibilityIdentifier("bronze.synth.color.\(i)")
                    }
                }
            }
        } actions: {
            Button("Cancelar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
            Button("OK") { save() }
                .buttonStyle(BronzeDeckButtonStyle(palette: .green))
                .disabled(!model.persistenceAvailable || model.isApplyingSnapshot)
                .accessibilityIdentifier("bronze.synth.preset.save")
        }
    }
    private func save() {
        model.renameSynthPreset(index, name: name, color: color)
        dismiss()
    }
}

/// Native counterpart of the original 30% playlist panel.
struct BronzeNativePlaylistSidebar: View {
    @ObservedObject var model: BronzeNativeAppModel
    @State private var setsOpen = false
    @State private var editing = false
    @State private var draggedID: String?
    @State private var renamedBlock: BronzePlaylistBlock?
    @State private var blockName = ""
    private var settings: BronzePlaylistSidebarSettings { model.playlistSidebar }
    private var scope: String { settings.scope }
    private var bundled: Bool { !BronzePlayerLayout.mobile && scope == "bundled" }
    private var playlist: BronzeUserPlaylist? { model.workspace.playlists.first { $0.id.uuidString == scope } }
    private var tracks: [(playlist: BronzeUserPlaylist, track: BronzeUserTrack)] {
        if let playlist { return playlist.tracks.map { (playlist, $0) } }
        return bundled ? [] : model.allSidebarTracks
    }
    private var blocks: [BronzePlaylistBlock] {
        playlist?.id == BronzeUserWorkspace.loopsPlaylistID ? [] : settings.blocks.filter { $0.scope == scope }
    }
    private var items: [String] {
        let available = tracks.map { $0.track.id.uuidString } + blocks.map { $0.id.uuidString }
        let order = (settings.order[scope] ?? []).filter { available.contains($0) }
        return order + available.filter { !order.contains($0) }
    }
    private var repeatEnabled: Bool { playlist?.repeatEnabled ?? settings.repeatEnabled }
    private var autoAdvance: Bool { playlist?.autoAdvance ?? settings.autoAdvance }
    private var isLoop: Bool { bundled || playlist?.isLoop == true }
    private var isLoops: Bool { playlist?.id == BronzeUserWorkspace.loopsPlaylistID }

    var body: some View {
        VStack(spacing: 8) {
            Button { setsOpen.toggle() } label: {
                HStack { Text(bundled ? "Loops Gospel" : playlist?.name ?? "All").lineLimit(1); Spacer(); Image(systemName: "chevron.down") }
            }.buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(height: 40)
                .accessibilityIdentifier("bronze.playlist.sets")
            if isLoop {
                Button(model.loopClickEnabled ? "Click ON" : "Click OFF") {
                    model.setLoopClickEnabled(!model.loopClickEnabled)
                }.buttonStyle(BronzeDeckButtonStyle(palette: model.loopClickEnabled ? .green : .red))
                    .frame(height: 36)
                    .accessibilityIdentifier("bronze.loop.click")
                    .accessibilityValue(model.loopClickEnabled ? "Estéreo" : "Canal R nos dois lados")
            } else {
            HStack(spacing: 5) {
                // Na playlist Loops o repeat fica armado e travado.
                Button { toggleRepeat() } label: {
                    HStack(spacing: 2) {
                        Image(systemName: "repeat")
                        if isLoops { Image(systemName: "lock.fill").font(.system(size: 9)) }
                    }
                }
                    .buttonStyle(BronzeDeckButtonStyle(palette: repeatEnabled ? .green : .red)).accessibilityLabel("Repetir música")
                    .accessibilityValue(isLoops ? "Sempre ligado" : repeatEnabled ? "Ligado" : "Desligado").frame(width: isLoops ? 54 : 44)
                // Loops: sem Auto e sem Add-BL (só o repeat travado e o Edit para mover os baixados).
                if !isLoops {
                    Button("Auto") { toggleAuto() }.buttonStyle(BronzeDeckButtonStyle(palette: autoAdvance ? .yellow : .red)).disabled(isLoop)
                    Button("Add-BL") { addBlock() }.buttonStyle(BronzeDeckButtonStyle(palette: .purple)).disabled(bundled)
                }
                Button("Edit") { editing.toggle() }.buttonStyle(BronzeDeckButtonStyle(palette: editing ? .green : .red)).disabled(bundled)
            }.frame(height: 48)
            }
            ZStack(alignment: .top) {
                ScrollView {
                    LazyVStack(spacing: 5) {
                        if bundled {
                            ForEach(Array(model.bundledLoops.enumerated()), id: \.element.id) { index, track in
                                Button { model.selectLoop(track) } label: { row(number: "\(index + 1)", name: track.name) }
                                    .buttonStyle(BronzeDeckButtonStyle(palette: model.selectedLoop?.id == track.id ? .green : .grey)).frame(height: 48)
                            }
                        } else {
                            ForEach(items, id: \.self) { id in
                                item(id)
                                    .onDrag { draggedID = editing ? id : nil; return NSItemProvider(object: id as NSString) }
                                    .onDrop(of: [.plainText], delegate: BronzePlaylistRowDrop(id: id, draggedID: $draggedID, enabled: editing, move: move))
                            }
                            if isLoops {
                                ForEach(model.pendingCatalogLoops) { item in
                                    BronzeCatalogLoopButton(model: model, account: model.account, item: item, sidebar: true).frame(height: 48)
                                }
                            }
                            if items.isEmpty && !isLoops { Text("Nenhuma música adicionada.").foregroundStyle(.secondary).padding(.vertical, 24) }
                        }
                    }
                }
                if setsOpen {
                    ScrollView {
                        VStack(spacing: 5) {
                            setButton("All", id: "all")
                            Divider()
                            if !BronzePlayerLayout.mobile { setButton("Loops Gospel", id: "bundled") }
                            ForEach(model.workspace.playlists) { list in setButton(list.name, id: list.id.uuidString) }
                        }.padding(7)
                    }.background(BronzeTheme.surface).clipShape(RoundedRectangle(cornerRadius: 8))
                }
            }
            if model.loadingLoop || model.importingMedia { ProgressView("Carregando…") }
        }.padding(8).font(.bronzeUI(12))
            .onAppear {
                if model.workspace.playlistSidebar == nil { model.editPlaylistSidebar { _ in } }
            }
            .sheet(item: $renamedBlock) { block in
                BronzeNativeModal(title: "Nome do bloco") {
                    TextField("Nome", text: $blockName).textFieldStyle(BronzeNativeFieldStyle())
                    Button("Salvar") {
                        model.editPlaylistSidebar { next in
                            if let index = next.blocks.firstIndex(where: { $0.id == block.id }) {
                                next.blocks[index].name = BronzeUserWorkspace.name(blockName, fallback: "Bloco")
                            }
                        }
                        renamedBlock = nil
                    }.buttonStyle(BronzeDeckButtonStyle(palette: .green)).frame(height: 44)
                }
            }
    }

    private func row(number: String, name: String) -> some View {
        HStack(spacing: 7) {
            Text(number).foregroundStyle(.secondary).frame(width: 27)
            Text(name).lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
            if editing { Image(systemName: "line.3.horizontal").foregroundStyle(.secondary) }
        }.padding(.horizontal, 9)
    }

    @ViewBuilder private func item(_ id: String) -> some View {
        if let block = blocks.first(where: { $0.id.uuidString == id }) {
            Button { blockName = block.name; renamedBlock = block } label: { row(number: "–", name: block.name) }
                .buttonStyle(BronzeDeckButtonStyle(palette: .purple)).frame(height: 48)
                .contextMenu {
                    Button("Renomear") { blockName = block.name; renamedBlock = block }
                    Button("Apagar bloco", role: .destructive) {
                        model.editPlaylistSidebar { $0.blocks.removeAll { $0.id == block.id }; $0.order[scope]?.removeAll { $0 == id } }
                    }
                }
        } else if let entry = tracks.first(where: { $0.track.id.uuidString == id }) {
            let index = items.prefix(while: { $0 != id }).filter { candidate in tracks.contains { $0.track.id.uuidString == candidate } }.count
            Button {
                guard !editing else { return }
                model.selectPlaylist(entry.playlist.id, preserveSidebarScope: true)
                model.selectUserTrack(entry.track.id)
            } label: { row(number: "\(index + 1)", name: entry.track.name) }
                .buttonStyle(BronzeDeckButtonStyle(palette: model.selectedLoop?.trackID == entry.track.id ? .green : .grey)).frame(height: 48)
                .modifier(BronzeTrackMenu(model: model, entry: entry, scope: scope))
        }
    }

    private func setButton(_ name: String, id: String) -> some View {
        Button(name) {
            model.editPlaylistSidebar { $0.scope = id }
            if id == "all" { model.selectPlaylist(BronzeUserWorkspace.libraryPlaylistID) }
            else if id == "bundled" { model.selectPlaylist(nil) }
            else if let uuid = UUID(uuidString: id) { model.selectPlaylist(uuid) }
            setsOpen = false; editing = false
        }.buttonStyle(BronzeDeckButtonStyle(palette: scope == id ? .green : .grey)).frame(height: 40)
    }

    private func toggleRepeat() {
        guard !isLoops else { return }
        if var next = playlist { next.repeatEnabled.toggle(); model.editPlaylist(next) }
        else { model.editPlaylistSidebar { $0.repeatEnabled.toggle() } }
    }
    private func toggleAuto() {
        if var next = playlist { next.autoAdvance.toggle(); model.editPlaylist(next) }
        else { model.editPlaylistSidebar { $0.autoAdvance.toggle() } }
    }
    private func addBlock() {
        let block = BronzePlaylistBlock(scope: scope, name: "Bloco \(blocks.count + 1)")
        let current = items
        model.editPlaylistSidebar { $0.blocks.append(block); $0.order[scope] = current + [block.id.uuidString] }
    }
    private func move(_ source: String, _ destination: String) {
        var order = items
        guard let from = order.firstIndex(of: source), let to = order.firstIndex(of: destination), from != to else { return }
        order.remove(at: from); order.insert(source, at: to)
        model.editPlaylistSidebar { $0.order[scope] = order }
        if var next = playlist {
            next.tracks = order.compactMap { id in next.tracks.first { $0.id.uuidString == id } }
            model.editPlaylist(next)
        }
    }
}

/// Menu das músicas da barra lateral: gravações têm Deletar/Exportar.
private struct BronzeTrackMenu: ViewModifier {
    @ObservedObject var model: BronzeNativeAppModel
    let entry: (playlist: BronzeUserPlaylist, track: BronzeUserTrack)
    let scope: String
    func body(content: Content) -> some View {
        if entry.playlist.id == BronzeUserWorkspace.myRecordPlaylistID {
            content.modifier(BronzeRecordingMenu(model: model, track: entry.track))
        } else if entry.playlist.id == BronzeUserWorkspace.loopsPlaylistID {
            content.modifier(BronzeLoopTrackMenu(model: model, account: model.account, track: entry.track))
        } else {
            content.contextMenu {
                Button(scope == "all" ? "Apagar música da biblioteca" : "Retirar da playlist", role: .destructive) {
                    if scope == "all" { model.removeLibraryTrack(entry.track.id) }
                    else { model.removeTrack(entry.track.id, playlistID: entry.playlist.id) }
                }
            }
        }
    }
}

/// Loop baixado da playlist Loops: cadeado se a biblioteca está bloqueada; tocar e segurar apaga o
/// arquivo (o loop volta para a lista de download).
struct BronzeLoopTrackMenu: ViewModifier {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let track: BronzeUserTrack
    @State private var deleting = false
    func body(content: Content) -> some View {
        content
            .overlay(alignment: .trailing) {
                if !account.libraryUnlocked { Image(systemName: "lock.fill").foregroundStyle(.white).padding(.trailing, 10).allowsHitTesting(false) }
            }
            .contextMenu {
                Button(role: .destructive) { deleting = true } label: { Label("Apagar loop baixado", systemImage: "trash") }
            }
            .alert("Apagar loop baixado?", isPresented: $deleting) {
                Button("Cancelar", role: .cancel) {}
                Button("Apagar", role: .destructive) { model.deleteCatalogLoop(track.id) }
            } message: { Text("\"\(track.name)\" sai deste aparelho e pode ser baixado de novo.") }
    }
}

/// Loop do R2 ainda não baixado. Biblioteca desbloqueada: tocar baixa. Bloqueada: cadeado.
struct BronzeCatalogLoopButton: View {
    @ObservedObject var model: BronzeNativeAppModel
    @ObservedObject var account: BronzeNativeAccount
    let item: BronzeLoopCatalog.Item
    let sidebar: Bool
    var body: some View {
        let downloading = model.loopDownloads.contains(item.key)
        let locked = !account.libraryUnlocked
        let button = Button { model.downloadCatalogLoop(item) } label: {
            HStack(spacing: 7) {
                Group {
                    if downloading { ProgressView().tint(.white).scaleEffect(0.7) }
                    else { Image(systemName: locked ? "lock.fill" : "arrow.down.circle") }
                }.frame(width: sidebar ? 27 : 18)
                Text(item.name).lineLimit(sidebar ? 1 : 2).frame(maxWidth: .infinity, alignment: .leading)
            }.padding(.horizontal, sidebar ? 9 : 0).opacity(locked ? 0.55 : 0.85)
        }
        .disabled(downloading)
        .accessibilityLabel(locked ? "\(item.name), bloqueado" : downloading ? "\(item.name), baixando" : "Baixar \(item.name)")
        if sidebar { button.buttonStyle(BronzeDeckButtonStyle(palette: .grey)) }
        else { button.buttonStyle(BronzePlaylistMusicStyle()) }
    }
}

/// Tocar e segurar numa gravação da My Record: Deletar (confirma) e Exportar
/// (WAV ou MP3 320 kbps, depois o seletor de pasta).
struct BronzeRecordingMenu: ViewModifier {
    @ObservedObject var model: BronzeNativeAppModel
    let track: BronzeUserTrack
    @State private var origin = UUID()
    @State private var deleting = false
    @State private var choosing = false
    private var export: Binding<BronzeNativeAppModel.RecordingExport?> {
        Binding(get: { model.recordingExport?.origin == origin ? model.recordingExport : nil },
                set: { if $0 == nil, model.recordingExport?.origin == origin { model.finishRecordingExport() } })
    }
    func body(content: Content) -> some View {
        content
            .overlay { if model.recordingExportBusy == origin { ProgressView().tint(.white) } }
            .contextMenu {
                Button { choosing = true } label: { Label("Exportar", systemImage: "square.and.arrow.up") }
                Button(role: .destructive) { deleting = true } label: { Label("Deletar", systemImage: "trash") }
            }
            .alert("Deletar gravação?", isPresented: $deleting) {
                Button("Cancelar", role: .cancel) {}
                Button("Deletar", role: .destructive) { model.deleteRecording(track.id) }
            } message: { Text("\"\(track.name)\" será apagada deste aparelho.") }
            .alert("Exportar gravação", isPresented: $choosing) {
                Button("WAV") { model.exportRecording(track.id, mp3: false, origin: origin) }
                Button("MP3 · 320 kbps") { model.exportRecording(track.id, mp3: true, origin: origin) }
                Button("Cancelar", role: .cancel) {}
            } message: { Text("Escolha o formato de \"\(track.name)\".") }
            .sheet(item: export, onDismiss: { if model.recordingExport?.origin == origin { model.finishRecordingExport() } }) { item in
                BronzeNativeDocumentExport(url: item.url) { model.finishRecordingExport() }
            }
    }
}

private struct BronzePlaylistRowDrop: DropDelegate {
    let id: String
    @Binding var draggedID: String?
    let enabled: Bool
    let move: (String, String) -> Void
    func validateDrop(info: DropInfo) -> Bool { enabled && draggedID != nil }
    func dropEntered(info: DropInfo) { if enabled, let source = draggedID, source != id { move(source, id) } }
    func dropUpdated(info: DropInfo) -> DropProposal? { DropProposal(operation: .move) }
    func performDrop(info: DropInfo) -> Bool { draggedID = nil; return enabled }
}

struct BronzeLearnOnHold: ViewModifier {
    @ObservedObject var model: BronzeNativeAppModel
    let target: String
    var tapAction: (() -> Void)? = nil
    @State private var open = false
    func body(content: Content) -> some View {
        Group {
            if let tapAction {
                content.bronzeTapHold(tap: tapAction, hold: { open = true })
            } else {
                #if targetEnvironment(macCatalyst)
                // Clique direito abre o MIDI Learn direto (sem menu "Mapear MIDI"): quem pega o clique é a
                // janela (BronzeAppWindow), antes do arrasto do fader, que segue no clique normal.
                content.background(BronzeSecondaryClickArea { open = true })
                #else
                content.simultaneousGesture(LongPressGesture(minimumDuration: 0.56, maximumDistance: 8).onEnded { _ in open = true })
                #endif
            }
        }
            .accessibilityAction(named: "MIDI Learn") { open = true }
            .fullScreenCover(isPresented: $open) { Group { BronzeMIDILearnDialog(model: model, target: target) }.bronzePhoneMargins() }
    }
}

private struct BronzeLearnActionKey: EnvironmentKey {
    static let defaultValue: (() -> Void)? = nil
}
extension EnvironmentValues {
    var bronzeLearnAction: (() -> Void)? {
        get { self[BronzeLearnActionKey.self] }
        set { self[BronzeLearnActionKey.self] = newValue }
    }
}
struct BronzeConfigLearn: ViewModifier {
    @ObservedObject var model: BronzeNativeAppModel
    let target: String
    @State private var open = false
    func body(content: Content) -> some View {
        // Sem alvo (canal do Bronze Drummer), o controle não abre o MIDI Learn.
        if target.isEmpty { content } else {
            content.environment(\.bronzeLearnAction, { open = true })
                .fullScreenCover(isPresented: $open) { Group { BronzeMIDILearnDialog(model: model, target: target) }.bronzePhoneMargins() }
        }
    }
}

struct BronzeEditDialog<Content: View, Actions: View>: View {
    let title: String
    var height: CGFloat = 430
    @ViewBuilder let content: () -> Content
    @ViewBuilder let actions: () -> Actions
    var body: some View {
        GeometryReader { g in
            VStack(spacing: 16) {
                Text(title).font(.bronzeUI(20)).foregroundStyle(Color.bronzeLight)
                ScrollView { content().frame(maxWidth: .infinity) }
                HStack(spacing: 8) { actions() }.frame(height: 44)
            }.padding(20)
                .frame(width: min(540, max(1, g.size.width - 24)), height: min(height, max(1, g.size.height - 24)))
                .background(BronzeTheme.surface).clipShape(RoundedRectangle(cornerRadius: 14))
                .frame(maxWidth: .infinity, maxHeight: .infinity)
        }.background(Color.black.opacity(0.65)).background(BronzeTransparentModalBackground())
            .preferredColorScheme(.dark)
    }
}

/// Intensidade da modulação (LFO, Tremolo e Pan dividem o mesmo valor).
struct BronzeModulationIntensityDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    let mode: Int
    @Environment(\.dismiss) private var dismiss
    private var config: BronzeModulePerformance { model.modulePerformance[moduleIndex] }
    var body: some View {
        BronzeEditDialog(title: "Intensidade · " + ["User", "LFO", "Tremolo", "Pan", "Wheel Rotary"][min(4, max(0, mode))], height: 330) {
            VStack(spacing: 12) {
                BronzeNativeValueKnob(definition: .init("Intensity", 0, 1, 1, .percent),
                    value: Binding(get: { config.modulationIntensity }, set: { value in
                        var next = config; next.modulationIntensity = min(1, max(0, value)); model.setPerformance(next, moduleIndex: moduleIndex)
                    }))
                    .modifier(BronzeConfigLearn(model: model, target: "performance:\(moduleIndex):modDepth"))
                    .frame(height: 150)
                Text("LFO, Tremolo e Pan usam a mesma intensidade.").font(.bronzeUI(10)).foregroundStyle(.secondary)
            }
        } actions: {
            Button("OK") { dismiss() }.buttonStyle(BronzeDeckButtonStyle(palette: .green))
        }
    }
}

/// Lists every module's SOLO so each one can be mapped to a MIDI control.
struct BronzeModuleSoloLearnDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    @Environment(\.dismiss) private var dismiss
    @State private var learnTarget: String?
    private let columns = [GridItem(.flexible(), spacing: 6), GridItem(.flexible(), spacing: 6), GridItem(.flexible(), spacing: 6)]
    var body: some View {
        BronzeEditDialog(title: "SOLO dos módulos", height: 350) {
            VStack(spacing: 12) {
                Text("Escolha o módulo e mova o controle MIDI que vai ligar e desligar o SOLO dele.")
                    .font(.bronzeUI(12)).multilineTextAlignment(.center)
                LazyVGrid(columns: columns, spacing: 6) {
                    ForEach(BronzePlayerLayout.moduleIDs, id: \.self) { module in
                        Button { learnTarget = "solo:\(module)" } label: {
                            VStack(spacing: 4) {
                                Text("Módulo \(BronzePlayerLayout.moduleNumber(module)) · SOLO").font(.bronzeUI(12))
                                Text(model.controlMapping("solo:\(module)").map { "CC \($0.controller) · CH \($0.channel)" } ?? "Ainda não mapeado")
                                    .font(.bronzeUI(10)).foregroundStyle(Color.bronzeLight)
                            }.frame(maxWidth: .infinity, minHeight: 52)
                        }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .bronze, selected: model.soloModule == module, size: 12))
                        .accessibilityIdentifier("bronze.solo.learn.\(module)")
                    }
                }
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
        }
        .fullScreenCover(isPresented: Binding(get: { learnTarget != nil }, set: { if !$0 { learnTarget = nil } })) {
            Group { BronzeMIDILearnDialog(model: model, target: learnTarget ?? "") }.bronzePhoneMargins()
        }
    }
}

/// Confirms saving a module in Favorites, with a name for it.
struct BronzeModuleFavoriteDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    @Environment(\.dismiss) private var dismiss
    // Nome do favorito: nasce com o nome original do timbre.
    @State private var name = ""
    private var soundName: String? { model.moduleSoundFonts[moduleIndex]?.name }
    private var finalName: String {
        let typed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        return String(BronzeUserWorkspace.name(typed.isEmpty ? soundName ?? "" : typed, fallback: "Favorito").prefix(40))
    }
    var body: some View {
        BronzeEditDialog(title: "Salvar favorito", height: 400) {
            VStack(spacing: 12) {
                if let soundName {
                    Text("Salvar o timbre \(soundName) com toda a configuração do módulo \(BronzePlayerLayout.moduleNumber(moduleIndex)) em Favorites?")
                        .font(.bronzeUI(13)).multilineTextAlignment(.center)
                    TextField("Nome do favorito", text: $name)
                        .textFieldStyle(BronzeNativeFieldStyle()).font(.bronzeUI(18))
                        .onChange(of: name) { if $0.count > 40 { name = String($0.prefix(40)) } }
                        .onSubmit { if model.saveModuleFavorite(moduleIndex, name: name) { dismiss() } }
                        .accessibilityIdentifier("bronze.favorite.name")
                    Text("Ele entra como " + BronzeNativeAppModel.favoriteLabel(model.moduleFavorites.count, name: finalName))
                        .font(.bronzeUI(15)).multilineTextAlignment(.center)
                        .accessibilityIdentifier("bronze.favorite.label")
                    Text("Ao escolher o favorito na biblioteca, o timbre e os ajustes voltam para o módulo. O volume e o ON/OFF do módulo não mudam.")
                        .font(.bronzeUI(10)).foregroundStyle(.secondary).multilineTextAlignment(.center)
                } else {
                    Text("Escolha um timbre neste módulo antes de salvar um favorito.")
                        .font(.bronzeUI(13)).multilineTextAlignment(.center)
                }
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
            Button("Salvar") { if model.saveModuleFavorite(moduleIndex, name: name) { dismiss() } }
                .buttonStyle(BronzeDeckButtonStyle(palette: .green)).disabled(soundName == nil)
                .accessibilityIdentifier("bronze.favorite.save")
        }
        .onAppear { if name.isEmpty { name = String((soundName ?? "").prefix(40)) } }
    }
}

struct BronzeMIDILearnDialog: View {
    @ObservedObject var model: BronzeNativeAppModel
    let target: String
    @Environment(\.dismiss) private var dismiss
    @State private var minimum = 0.0
    @State private var maximum = 1.0
    @State private var inverted = false
    @State private var minimumEnd = false
    @State private var clear = false
    private var note: Bool { target.hasPrefix("note:") }
    private var continuous: Bool { BronzeMIDITarget.available.first(where: { $0.id == target })?.continuous == true }
    private var canConfirm: Bool { note ? model.midiLearnNoteCandidate != nil : model.midiLearnCandidate != nil }
    var body: some View {
        BronzeEditDialog(title: BronzeMIDITarget.available.first(where: { $0.id == target })?.name ?? "Mapeamento MIDI", height: continuous ? 480 : 310) {
            VStack(spacing: 12) {
                Text(note ? "NOTE" : "CC").font(.bronzeUI(25)).padding(12).background(Color.bronze.opacity(0.2)).clipShape(RoundedRectangle(cornerRadius: 8))
                Text(note ? "Learn Note" : "Learn CC").font(.bronzeUI(18))
                Text(model.midiLearnMessage).font(.bronzeUI(12)).multilineTextAlignment(.center)
                Text(note ? model.midiLearnNoteCandidate.map { "Mapeamento: Nota \($0) · CH 10" } ?? "Ainda não mapeado"
                    : model.midiLearnCandidate.map { "Mapeamento: \($0.label) · CH \($0.channel)" } ?? "Ainda não mapeado")
                    .font(.bronzeUI(11)).foregroundStyle(Color.bronzeLight)
                if continuous {
                    Button("Inverter") { inverted.toggle() }.buttonStyle(BronzeDeckButtonStyle(palette: inverted ? .green : .grey, selected: inverted)).frame(height: 34)
                    HStack(spacing: 8) {
                        Button("Mínimo  " + model.mappedControlText(target, normalized: minimum)) { minimumEnd = true }
                            .buttonStyle(BronzeDeckButtonStyle(palette: minimumEnd ? .bronze : .grey, selected: minimumEnd))
                        Button("Máximo  " + model.mappedControlText(target, normalized: maximum)) { minimumEnd = false }
                            .buttonStyle(BronzeDeckButtonStyle(palette: minimumEnd ? .grey : .bronze, selected: !minimumEnd))
                    }.frame(height: 38)
                    GeometryReader { g in
                        let width = max(1, g.size.width - 24)
                        ZStack(alignment: .leading) {
                            Capsule().fill(.gray.opacity(0.35)).frame(height: 6)
                            Capsule().fill(Color.bronzeLight).frame(width: max(1, width * (maximum - minimum)), height: 6).offset(x: 12 + width * minimum)
                            ForEach([true, false], id: \.self) { low in
                                Circle().fill(minimumEnd == low ? Color.bronzeLight : .white).frame(width: 24, height: 24)
                                    .offset(x: width * (low ? minimum : maximum))
                                    .zIndex(minimumEnd == low ? 1 : 0)
                                    .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .named("ccRange")).onChanged { event in
                                        minimumEnd = low
                                        let n = min(1, max(0, (event.location.x - 12) / width))
                                        if low { minimum = min(maximum, n) } else { maximum = max(minimum, n) }
                                    })
                                    .accessibilityLabel(low ? "Limite mínimo" : "Limite máximo")
                                    .accessibilityValue(model.mappedControlText(target, normalized: low ? minimum : maximum))
                                    .accessibilityAdjustableAction { direction in
                                        let delta = direction == .increment ? 0.01 : -0.01
                                        if low { minimum = min(maximum, max(0, minimum + delta)) }
                                        else { maximum = max(minimum, min(1, maximum + delta)) }
                                    }
                            }
                        }.frame(height: g.size.height).coordinateSpace(name: "ccRange")
                    }.frame(height: 32)
                    Text("Arraste as duas alças para definir o mínimo e o máximo do curso do CC.").font(.bronzeUI(10)).foregroundStyle(.secondary)
                }
            }
        } actions: {
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back))
            Button("Clean") { clear = true }.buttonStyle(BronzeDeckButtonStyle(palette: .red))
            Button("OK") { model.commitMIDILearnDraft(target, minimum: minimum, maximum: maximum, inverted: inverted); dismiss() }
                .buttonStyle(BronzeDeckButtonStyle(palette: .green)).disabled(!canConfirm)
        }
        .onAppear {
            if let map = model.controlMapping(target) { minimum = map.minimum; maximum = map.maximum; inverted = map.inverted }
            model.beginMIDILearnDraft(target)
        }
        .onDisappear { model.cancelMIDILearnDraft() }
        .alert("Limpar mapeamento?", isPresented: $clear) {
            Button("Cancelar", role: .cancel) {}
            Button("Limpar", role: .destructive) { model.clearMIDIMapping(target); dismiss() }
        } message: { Text("O mapeamento deste controle será removido.") }
    }
}

private struct BronzePlaylistMusicStyle: ButtonStyle {
    var palette: BronzeDeckPalette? = nil
    var selected = false
    func makeBody(configuration: Configuration) -> some View {
        let colors = palette?.colors ?? (selected
            ? [Color(bronzeHex: 0x168b3d), Color(bronzeHex: 0x063c1a)]
            : [Color(bronzeHex: 0x2f2f33), Color(bronzeHex: 0x0f0f11)])
        configuration.label.font(.bronzeUI(12)).lineLimit(2)
            .multilineTextAlignment(.leading).foregroundStyle(Color.white)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
            .padding(.horizontal, 8)
            .background(LinearGradient(colors: Array(colors.prefix(2)), startPoint: .topLeading, endPoint: .bottomTrailing))
            .clipShape(BronzeTheme.buttonShape)
            .overlay(BronzeTheme.buttonShape.strokeBorder(selected ? Color(bronzeHex: 0x41ea77) : Color(bronzeHex: 0x65564c), lineWidth: 1.5).allowsHitTesting(false))
            .brightness(configuration.isPressed ? 0.12 : 0)
    }
}
