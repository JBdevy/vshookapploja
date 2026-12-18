import Foundation

/// Onde o app Bronze Keys e o Audio Unit guardam o que é comum aos dois: a
/// sessão (presets, módulos, Pads/FX, playlist), os timbres baixados, as mídias
/// e a liberação da biblioteca. Fica no App Group, que os dois processos leem.
enum BronzeSharedStorage {
    /// Grupo definido no Info.plist (BRONZE_APP_GROUP) de cada alvo.
    static let appGroupID: String? = {
        guard let value = Bundle.main.object(forInfoDictionaryKey: "BronzeAppGroup") as? String,
              !value.isEmpty, !value.hasPrefix("$(") else { return nil }
        return value
    }()

    static let containerURL: URL? = {
        #if canImport(Darwin)
        return appGroupID.flatMap { FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: $0) }
        #else
        return nil
        #endif
    }()

    static let defaults: UserDefaults = appGroupID.flatMap { UserDefaults(suiteName: $0) } ?? .standard

    /// Application Support compartilhado. Na primeira abertura do app depois da
    /// atualização, a pasta antiga (só do app) é movida para o grupo.
    static func applicationSupportDirectory() throws -> URL {
        let local = try FileManager.default.url(for: .applicationSupportDirectory,
            in: .userDomainMask, appropriateFor: nil, create: true)
        guard let containerURL else { return local }
        let shared = containerURL.appendingPathComponent("Library/Application Support", isDirectory: true)
        try FileManager.default.createDirectory(at: shared, withIntermediateDirectories: true)
        if !BronzeHost.isAudioUnit { migrate(from: local, to: shared) }
        return shared
    }

    private static let migrationLock = NSLock()
    private static var migrated = false

    private static func migrate(from local: URL, to shared: URL) {
        migrationLock.lock(); defer { migrationLock.unlock() }
        guard !migrated else { return }
        migrated = true
        let manager = FileManager.default
        for name in ["BronzeKeys", "BronzeKeysUITests"] {
            let old = local.appendingPathComponent(name, isDirectory: true)
            let new = shared.appendingPathComponent(name, isDirectory: true)
            guard manager.fileExists(atPath: old.path) else { continue }
            if !manager.fileExists(atPath: new.path) {
                do { try manager.moveItem(at: old, to: new); continue }
                catch { NSLog("[BronzeStorage] mover %@: %@", name, error.localizedDescription) }
            }
            // O Audio Unit criou a pasta antes do app abrir: junta o que só existe na antiga.
            merge(old, into: new)
        }
        let standard = UserDefaults.standard
        if standard.bool(forKey: BronzeSharedKeys.cpfLibraryUnlocked) {
            defaults.set(true, forKey: BronzeSharedKeys.cpfLibraryUnlocked)
        }
    }

    private static func merge(_ source: URL, into target: URL) {
        let manager = FileManager.default
        guard let items = try? manager.contentsOfDirectory(at: source, includingPropertiesForKeys: [.isDirectoryKey]) else { return }
        for item in items {
            let destination = target.appendingPathComponent(item.lastPathComponent)
            let isDirectory = (try? item.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true
            if !manager.fileExists(atPath: destination.path) {
                try? manager.moveItem(at: item, to: destination)
            } else if isDirectory {
                merge(item, into: destination)
            } else if item.lastPathComponent == "native-session.json" {
                // A sessão do app vale mais que a criada pelo Audio Unit sem dados.
                let oldDate = (try? item.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
                let newDate = (try? destination.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
                if oldDate > newDate { _ = try? manager.replaceItemAt(destination, withItemAt: item) }
            }
        }
    }
}

enum BronzeSharedKeys {
    static let cpfLibraryUnlocked = "bronze.libraryUnlocked"
    /// Device key from the library unlock; the app checks it online to know if access was blocked.
    static let cpfLibraryToken = "bronze.libraryAccessToken"
    /// Compra na App Store vista pelo app; o Audio Unit não consulta a loja.
    static let appleLibraryUnlocked = "bronze.appleLibraryUnlocked"
}

/// Diferenças entre o app e o Audio Unit (app "Bronze Keys AU", só no Mac).
enum BronzeHost {
    static let isAudioUnit = Bundle.main.bundleURL.pathExtension == "appex"
}
