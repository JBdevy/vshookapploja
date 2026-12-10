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

    /// Sons de fábrica para o Audio Unit. O sandbox do Mac não deixa a extensão
    /// ler o app; ele publica uma cópia no App Group. No APFS a cópia é um clone
    /// e não ocupa espaço. Refaz a cada nova versão do app.
    static func publishFactorySounds() {
        #if targetEnvironment(macCatalyst)
        guard !BronzeHost.isAudioUnit, let containerURL, let resources = Bundle.main.resourceURL else { return }
        let manager = FileManager.default
        let support = containerURL.appendingPathComponent("Library/Application Support", isDirectory: true)
        let target = support.appendingPathComponent("BronzeFactory", isDirectory: true)
        let stampURL = target.appendingPathComponent(".version")
        let info = Bundle.main.infoDictionary ?? [:]
        let stamp = "\(info["CFBundleShortVersionString"] ?? "")-\(info["CFBundleVersion"] ?? "")"
        if (try? String(contentsOf: stampURL, encoding: .utf8)) == stamp { return }
        let staging = support.appendingPathComponent("BronzeFactory-\(UUID().uuidString)", isDirectory: true)
        do {
            try manager.createDirectory(at: staging, withIntermediateDirectories: true)
            for name in ["hook-b3", "pads", "fx-1", "loops", "InstrumentCatalog.json", "CatSynth.json", "ModuleFactory.json"] {
                let source = resources.appendingPathComponent(name)
                guard manager.fileExists(atPath: source.path) else { continue }
                try manager.copyItem(at: source, to: staging.appendingPathComponent(name))
            }
            try stamp.write(to: staging.appendingPathComponent(".version"), atomically: true, encoding: .utf8)
            if manager.fileExists(atPath: target.path) {
                _ = try manager.replaceItemAt(target, withItemAt: staging)
            } else {
                try manager.moveItem(at: staging, to: target)
            }
        } catch {
            NSLog("[BronzeStorage] publicar sons de fábrica: %@", error.localizedDescription)
            try? manager.removeItem(at: staging)
        }
        #endif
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
    /// Compra na App Store vista pelo app; o Audio Unit não consulta a loja.
    static let appleLibraryUnlocked = "bronze.appleLibraryUnlocked"
}

/// Diferenças entre o app e o Audio Unit (extensão dentro do app, só no Mac).
enum BronzeHost {
    static let isAudioUnit = Bundle.main.bundleURL.pathExtension == "appex"
}

extension Bundle {
    /// Sons de fábrica e catálogos. No Audio Unit vêm do app que o contém ou,
    /// quando o sandbox não deixa ler o app, da cópia publicada no App Group.
    /// Mesma regra de HookKeysNativeEngine.resourceBundle.
    static var bronzeResources: Bundle {
        bronzeResourcesLock.lock(); defer { bronzeResourcesLock.unlock() }
        if let cached = bronzeResourcesCache { return cached }
        guard BronzeHost.isAudioUnit else { bronzeResourcesCache = .main; return .main }
        var appURL = Bundle.main.bundleURL.deletingLastPathComponent().deletingLastPathComponent()
        if appURL.pathExtension != "app" { appURL = appURL.deletingLastPathComponent() }
        if let app = Bundle(url: appURL), readable(app) { bronzeResourcesCache = app; return app }
        if let factory = BronzeSharedStorage.containerURL?
            .appendingPathComponent("Library/Application Support/BronzeFactory", isDirectory: true),
           let bundle = Bundle(url: factory), readable(bundle) {
            bronzeResourcesCache = bundle
            return bundle
        }
        return .main
    }

    private static let bronzeResourcesLock = NSLock()
    private static var bronzeResourcesCache: Bundle?

    private static func readable(_ bundle: Bundle) -> Bool {
        guard let url = bundle.url(forResource: "ModuleFactory", withExtension: "json") else { return false }
        return FileManager.default.isReadableFile(atPath: url.path)
    }
}
