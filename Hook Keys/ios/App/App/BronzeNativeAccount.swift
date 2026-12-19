import Foundation
import Combine
import Security
import StoreKit

enum BronzeAPIError: LocalizedError {
    case response(Int, String)
    case invalid
    var errorDescription: String? {
        switch self { case .response(_, let message): return message; case .invalid: return "Resposta inválida ao baixar o timbre." }
    }
}

#if DEBUG && targetEnvironment(macCatalyst)
enum BronzeKeychain {
    private static func query(_ key: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "com.hookdeveloper.hookkeys.native",
         kSecAttrAccount as String: key]
    }
    static func read(_ key: String) throws -> Data? {
        var request = query(key); request[kSecReturnData as String] = true; request[kSecMatchLimit as String] = kSecMatchLimitOne
        var result: CFTypeRef?
        let status = SecItemCopyMatching(request as CFDictionary, &result)
        if status == errSecItemNotFound { return nil }
        guard status == errSecSuccess, let data = result as? Data else { throw BronzeAPIError.response(0, "Não foi possível acessar o Keychain (\(status)).") }
        return data
    }
    static func write(_ data: Data, key: String) throws {
        let attributes: [String: Any] = [kSecValueData as String: data, kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]
        var status = SecItemUpdate(query(key) as CFDictionary, attributes as CFDictionary)
        if status == errSecItemNotFound {
            var item = query(key); attributes.forEach { item[$0.key] = $0.value }
            status = SecItemAdd(item as CFDictionary, nil)
        }
        guard status == errSecSuccess else { throw BronzeAPIError.response(0, "Não foi possível salvar a sessão com segurança (\(status)).") }
    }
    static func remove(_ key: String) { SecItemDelete(query(key) as CFDictionary) }

}
#endif

@MainActor
final class BronzeNativeAccount: ObservableObject {
    private static let libraryUnlockKey = BronzeSharedKeys.cpfLibraryUnlocked
    private static let libraryActivationURL = URL(string: "https://hookupdate7.up.railway.app/api/orangekey/library/activate")!
    private static let libraryStatusURL = URL(string: "https://hookupdate7.up.railway.app/api/orangekey/library/status")!
    static let blockedLibraryMessage = "Seu acesso à biblioteca foi bloqueado. Entre em contato com o suporte ReiVsOficial no Instagram."
    private static let libraryProductID = "BronzeKeysCompra"
    @Published private(set) var cpfLibraryUnlocked = BronzeSharedStorage.defaults.bool(forKey: libraryUnlockKey)
        || UserDefaults.standard.bool(forKey: libraryUnlockKey)
    @Published private(set) var appleLibraryUnlocked = BronzeHost.isAudioUnit
        && BronzeSharedStorage.defaults.bool(forKey: BronzeSharedKeys.appleLibraryUnlocked)
    @Published private(set) var storeOperationInProgress = false
    /// Shown once when the server reports that this device lost library access.
    @Published var libraryRevokedMessage: String?
    private var verifyingLibraryAccess = false
    @Published private(set) var categories: [BronzeCatalogCategory] = []
    private var soundsByID: [String: BronzeCatalogSound] = [:]
    private var freeSoundIDs = Set<String>()
    private var downloadableSounds: [BronzeCatalogSound] = []
    private var freeDownloadableSounds: [BronzeCatalogSound] = []
    private var downloadableBytes = 0.0
    private var freeDownloadableBytes = 0.0
    private var appleEntitlementRevision = 0
    @Published private(set) var catalogBusy = false
    @Published private(set) var downloading: String?
    @Published private(set) var message = ""

    private let downloadConfiguration: URLSessionConfiguration = {
        let configuration = URLSessionConfiguration.ephemeral
        configuration.timeoutIntervalForRequest = 25
        configuration.timeoutIntervalForResource = 600
        configuration.httpShouldSetCookies = false
        configuration.urlCache = nil
        return configuration
    }()

    var libraryUnlocked: Bool { cpfLibraryUnlocked || appleLibraryUnlocked }

    var availableLibraryDownloads: [BronzeCatalogSound] {
        libraryUnlocked ? downloadableSounds : freeDownloadableSounds
    }

    /// Quantidade de timbres da biblioteca inteira, mesmo bloqueada.
    var libraryTotalSounds: Int { downloadableSounds.count }

    var availableLibraryDownloadBytes: Double {
        libraryUnlocked ? downloadableBytes : freeDownloadableBytes
    }

    func canAccess(_ sound: BronzeCatalogSound) -> Bool {
        libraryUnlocked || freeSoundIDs.contains(sound.id)
    }

    private func installCatalog(_ categories: [BronzeCatalogCategory]) {
        let sounds = categories.flatMap(\.sounds)
        downloadableSounds = sounds.filter { !$0.objectKey.isEmpty }
        soundsByID = Dictionary(sounds.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first })
        freeSoundIDs = Set(categories.compactMap { category in
            (category.sounds.first { !$0.objectKey.isEmpty } ?? category.sounds.first)?.id
        })
        freeDownloadableSounds = downloadableSounds.filter { freeSoundIDs.contains($0.id) }
        downloadableBytes = downloadableSounds.reduce(0) { $0 + Double($1.byteSize ?? 0) }
        freeDownloadableBytes = freeDownloadableSounds.reduce(0) { $0 + Double($1.byteSize ?? 0) }
        self.categories = categories
    }

    func observeApplePurchases() async {
        await refreshApplePurchase()
        for await result in StoreKit.Transaction.updates {
            guard case .verified(let transaction) = result,
                  transaction.productID == Self.libraryProductID else { continue }
            await refreshApplePurchase()
            await transaction.finish()
        }
    }

    private func refreshApplePurchase() async {
        appleEntitlementRevision &+= 1
        let revision = appleEntitlementRevision
        var entitled = false
        for await result in StoreKit.Transaction.currentEntitlements {
            if case .verified(let transaction) = result,
               transaction.productID == Self.libraryProductID, transaction.revocationDate == nil {
                entitled = true
                break
            }
        }
        guard revision == appleEntitlementRevision, !Task.isCancelled else { return }
        if BronzeHost.isAudioUnit {
            // A compra é feita e conferida pelo app; o Audio Unit segue o que ele registrou.
            entitled = entitled || BronzeSharedStorage.defaults.bool(forKey: BronzeSharedKeys.appleLibraryUnlocked)
        } else {
            BronzeSharedStorage.defaults.set(entitled, forKey: BronzeSharedKeys.appleLibraryUnlocked)
        }
        if appleLibraryUnlocked != entitled { appleLibraryUnlocked = entitled }
    }

    /// Relê a liberação feita pelo app (compra ou cadastro) enquanto o Audio Unit está aberto.
    func refreshSharedUnlock() {
        let defaults = BronzeSharedStorage.defaults
        // Follows the app both ways: an unlock and a block it received online.
        let shared = defaults.bool(forKey: Self.libraryUnlockKey)
        if shared != cpfLibraryUnlocked { cpfLibraryUnlocked = shared }
        if BronzeHost.isAudioUnit, defaults.bool(forKey: BronzeSharedKeys.appleLibraryUnlocked), !appleLibraryUnlocked {
            appleLibraryUnlocked = true
        }
    }

    func buyLibraryThroughApple() async throws {
        guard !libraryUnlocked, !storeOperationInProgress else { return }
        if BronzeHost.isAudioUnit {
            throw BronzeAPIError.response(0, "Para comprar a biblioteca, abra o app Bronze Keys. Depois da compra ela fica liberada aqui também.")
        }
        storeOperationInProgress = true
        defer { storeOperationInProgress = false }
        await refreshApplePurchase()
        guard !libraryUnlocked else { return }
        guard let product = try await Product.products(for: [Self.libraryProductID]).first,
              product.type == .nonConsumable else {
            throw BronzeAPIError.response(0, "A compra da biblioteca está indisponível na App Store.")
        }
        switch try await product.purchase() {
        case .success(let result):
            guard case .verified(let transaction) = result,
                  transaction.productID == Self.libraryProductID, transaction.revocationDate == nil else {
                throw BronzeAPIError.response(0, "Não foi possível verificar a compra na App Store.")
            }
            appleEntitlementRevision &+= 1
            appleLibraryUnlocked = true
            BronzeSharedStorage.defaults.set(true, forKey: BronzeSharedKeys.appleLibraryUnlocked)
            await transaction.finish()
        case .pending:
            throw BronzeAPIError.response(0, "A compra aguarda aprovação. A biblioteca será liberada após a confirmação.")
        case .userCancelled:
            break
        @unknown default:
            throw BronzeAPIError.response(0, "Não foi possível concluir a compra na App Store.")
        }
    }

    func restoreApplePurchase() async throws {
        guard !storeOperationInProgress else { return }
        if BronzeHost.isAudioUnit {
            refreshSharedUnlock()
            if libraryUnlocked { return }
            throw BronzeAPIError.response(0, "Para restaurar a compra, abra o app Bronze Keys. A biblioteca liberada no app vale aqui também.")
        }
        storeOperationInProgress = true
        defer { storeOperationInProgress = false }
        try await AppStore.sync()
        await refreshApplePurchase()
        if !appleLibraryUnlocked {
            throw BronzeAPIError.response(0, "Nenhuma compra da biblioteca foi encontrada nesta Conta Apple.")
        }
    }

    /// Returns the monthly unlock limit to show in the terms after a successful unlock.
    @discardableResult
    func unlockLibrary(email: String, cpf: String) async throws -> Int? {
        guard !cpfLibraryUnlocked else { return nil }
        var request = URLRequest(url: Self.libraryActivationURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        request.httpShouldHandleCookies = false
        request.httpBody = try JSONEncoder().encode(["email": email.trimmingCharacters(in: .whitespacesAndNewlines),
                                                       "cpf": cpf.trimmingCharacters(in: .whitespacesAndNewlines)])
        let session = URLSession(configuration: downloadConfiguration)
        defer { session.finishTasksAndInvalidate() }
        let (data, response) = try await session.data(for: request)
        let result = try? JSONDecoder().decode(LibraryActivation.self, from: data)
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard (200..<300).contains(status), result?.ok == true, result?.libraryUnlocked == true else {
            throw BronzeAPIError.response(status, result?.error ?? "Não foi possível validar o cadastro agora.")
        }
        BronzeSharedStorage.defaults.set(true, forKey: Self.libraryUnlockKey)
        UserDefaults.standard.set(true, forKey: Self.libraryUnlockKey)
        if let token = result?.accessToken, token.count == 64 {
            BronzeSharedStorage.defaults.set(token, forKey: BronzeSharedKeys.cpfLibraryToken)
        }
        libraryRevokedMessage = nil
        cpfLibraryUnlocked = true
        return result?.monthlyUnlockLimit
    }

    /// Asks the server, when online, whether this device's unlock is still valid. A client
    /// blocked in the panel, deleted or refunded is locked again; offline nothing changes.
    func verifyLibraryAccess() async {
        guard !BronzeHost.isAudioUnit, cpfLibraryUnlocked, !verifyingLibraryAccess,
              let token = BronzeSharedStorage.defaults.string(forKey: BronzeSharedKeys.cpfLibraryToken) else { return }
        verifyingLibraryAccess = true
        defer { verifyingLibraryAccess = false }
        var request = URLRequest(url: Self.libraryStatusURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        request.httpShouldHandleCookies = false
        request.httpBody = try? JSONEncoder().encode(["token": token])
        let session = URLSession(configuration: downloadConfiguration)
        defer { session.finishTasksAndInvalidate() }
        guard let (data, response) = try? await session.data(for: request),
              (response as? HTTPURLResponse)?.statusCode == 200,
              let status = try? JSONDecoder().decode(LibraryStatus.self, from: data), status.ok,
              status.active == false else { return }
        revokeLibraryAccess(message: status.message ?? Self.blockedLibraryMessage)
    }

    private func revokeLibraryAccess(message: String) {
        for defaults in [BronzeSharedStorage.defaults, UserDefaults.standard] {
            defaults.set(false, forKey: Self.libraryUnlockKey)
        }
        BronzeSharedStorage.defaults.removeObject(forKey: BronzeSharedKeys.cpfLibraryToken)
        cpfLibraryUnlocked = false
        libraryRevokedMessage = message
    }

    private struct LibraryActivation: Decodable {
        let ok: Bool
        let libraryUnlocked: Bool?
        let accessToken: String?
        let monthlyUnlockLimit: Int?
        let error: String?
    }

    private struct LibraryStatus: Decodable {
        let ok: Bool
        let active: Bool
        let message: String?
    }

    func sound(withID id: String) -> BronzeCatalogSound? {
        soundsByID[id]
    }

    func loadCatalog() async {
        guard categories.isEmpty, !catalogBusy else { return }
        #if DEBUG && (targetEnvironment(simulator) || targetEnvironment(macCatalyst))
        if ProcessInfo.processInfo.environment["BRONZE_LIBRARY_UI_TEST"] == "1" {
            installCatalog([BronzeCatalogCategory(id: "fixture", name: "Pianos", visibleModule: nil,
                sounds: (0..<20).map { BronzeCatalogSound(id: "fixture-\($0)", name: "Piano \($0 + 1)", categoryID: "fixture",
                    objectKey: "fixture.sf2", version: 1, byteSize: 50_000_000, sha256: nil) })])
            return
        }
        #endif
        catalogBusy = true
        defer { catalogBusy = false }
        do {
            guard let file = Bundle.main.url(forResource: "InstrumentCatalog", withExtension: "json") else { throw BronzeNativeCatalog.Invalid.payload }
            let catalog = try await Task.detached(priority: .userInitiated) {
                try BronzeNativeCatalog.parse(Data(contentsOf: file))
            }.value
            installCatalog(catalog)
        } catch {
            message = "Não foi possível ler a biblioteca instalada. \(error.localizedDescription)"
        }
    }
    func download(_ sound: BronzeCatalogSound, progress: @escaping @MainActor @Sendable (Int64, Int64) -> Void) async throws -> URL {
        guard canAccess(sound) else {
            throw BronzeAPIError.response(403, "Desbloqueie a biblioteca para baixar este timbre.")
        }
        guard downloading == nil else { throw BronzeAPIError.response(0, "Já existe um timbre sendo baixado. Aguarde ou cancele o download atual.") }
        downloading = sound.id; defer { downloading = nil }
        guard let url = URL(string: sound.objectKey), url.scheme == "https",
              url.host == "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev", url.user == nil, url.password == nil else {
            throw BronzeAPIError.response(0, "Este timbre não está disponível para download.")
        }
        let observer = BronzeCatalogDownloadObserver(progress: progress)
        let (temporary, response) = try await observer.download(from: url, configuration: downloadConfiguration)
        defer { try? FileManager.default.removeItem(at: temporary) }
        try Task.checkCancellation()
        guard let http = response as? HTTPURLResponse, http.url?.scheme == "https" else { throw BronzeAPIError.invalid }
        guard http.statusCode == 200 else { throw BronzeAPIError.response(http.statusCode, "O servidor do arquivo respondeu HTTP \(http.statusCode). Tente baixar novamente.") }
        let size = try temporary.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
        guard size > 12 else { throw BronzeAPIError.response(0, "O arquivo recebido está vazio ou incompleto.") }
        let encoding = http.value(forHTTPHeaderField: "Content-Encoding")?.lowercased() ?? "identity"
        let expected = http.expectedContentLength
        guard encoding != "identity" || expected < 0 || expected == Int64(size) else {
            throw BronzeAPIError.response(0, "O download do timbre veio incompleto.")
        }
        progress(Int64(size), Int64(size))
        let destination = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        var delivered = false
        defer { if !delivered { try? FileManager.default.removeItem(at: destination) } }
        let safeName = BronzeNativeBackup.fileName(user: sound.name).replacingOccurrences(of: ".bkbackup", with: ".sf2")
        let output = destination.appendingPathComponent(String(safeName.dropFirst(7)))
        // Validate and move the downloaded file off the UI thread.
        let downloaded = try await Task.detached(priority: .utility) {
            let input = try FileHandle(forReadingFrom: temporary); defer { try? input.close() }
            let header = try input.read(upToCount: 12) ?? Data()
            guard header.count == 12, String(data: header.prefix(4), encoding: .ascii) == "RIFF",
                  String(data: header.suffix(4), encoding: .ascii) == "sfbk" else { throw BronzeAPIError.response(0, "O arquivo recebido não é um timbre SF2 válido.") }
            let riffSize = UInt64(header.withUnsafeBytes { UInt32(littleEndian: $0.loadUnaligned(fromByteOffset: 4, as: UInt32.self)) }) + 8
            guard riffSize <= UInt64(size) else {
                throw BronzeAPIError.response(0, "O download do timbre veio incompleto.")
            }
            try FileManager.default.createDirectory(at: destination, withIntermediateDirectories: true)
            try FileManager.default.moveItem(at: temporary, to: output)
            return output
        }.value
        try Task.checkCancellation()
        delivered = true
        return downloaded
    }

    // Only a UUID directory created by download(), never an imported user file.
    func discardDownload(_ url: URL) {
        let directory = url.deletingLastPathComponent().standardizedFileURL
        guard UUID(uuidString: directory.lastPathComponent) != nil,
              directory.deletingLastPathComponent().resolvingSymlinksInPath().path == FileManager.default.temporaryDirectory.resolvingSymlinksInPath().standardizedFileURL.path,
              url.pathExtension.lowercased() == "sf2" else { return }
        try? FileManager.default.removeItem(at: directory)
    }
}

// A download task without a completion-handler adapter delivers byte callbacks
// to the session delegate on iOS 15/16. Files stay on disk throughout transfer.
private final class BronzeCatalogDownloadObserver: NSObject, URLSessionDownloadDelegate, @unchecked Sendable {
    private let progress: @MainActor @Sendable (Int64, Int64) -> Void
    private let lock = NSLock()
    private var lastUpdate = 0.0
    private var continuation: CheckedContinuation<(URL, URLResponse), Error>?
    private var task: URLSessionDownloadTask?
    private var cancelled = false
    init(progress: @escaping @MainActor @Sendable (Int64, Int64) -> Void) { self.progress = progress }

    func download(from url: URL, configuration: URLSessionConfiguration) async throws -> (URL, URLResponse) {
        let session = URLSession(configuration: configuration, delegate: self, delegateQueue: nil)
        defer { session.finishTasksAndInvalidate() }
        return try await withTaskCancellationHandler(operation: {
            try await withCheckedThrowingContinuation { continuation in
                lock.lock()
                if cancelled {
                    lock.unlock(); continuation.resume(throwing: CancellationError()); return
                }
                self.continuation = continuation
                let next = session.downloadTask(with: url)
                task = next
                lock.unlock()
                next.resume()
            }
        }, onCancel: { self.cancel() })
    }
    private func cancel() {
        lock.lock(); cancelled = true; let active = task; lock.unlock()
        active?.cancel()
    }
    private func finish(_ result: Result<(URL, URLResponse), Error>) {
        lock.lock()
        let pending = continuation; continuation = nil; task = nil
        let wasCancelled = cancelled
        lock.unlock()
        if pending == nil || wasCancelled {
            if case .success(let value) = result { try? FileManager.default.removeItem(at: value.0) }
        }
        if wasCancelled { pending?.resume(throwing: CancellationError()) }
        else { pending?.resume(with: result) }
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask,
                    didWriteData bytesWritten: Int64, totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        let now = ProcessInfo.processInfo.systemUptime
        lock.lock()
        let publish = !cancelled && (now - lastUpdate >= 0.1 || (totalBytesExpectedToWrite > 0 && totalBytesWritten >= totalBytesExpectedToWrite))
        if publish { lastUpdate = now }
        lock.unlock()
        guard publish else { return }
        Task { @MainActor [progress] in progress(totalBytesWritten, totalBytesExpectedToWrite) }
    }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
        // Delegate temporary files disappear when this callback returns.
        let saved = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString + ".download")
        do {
            guard let response = downloadTask.response else { throw URLError(.badServerResponse) }
            try FileManager.default.moveItem(at: location, to: saved)
            finish(.success((saved, response)))
        } catch { try? FileManager.default.removeItem(at: saved); finish(.failure(error)) }
    }
    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        if let error { finish(.failure(error)) }
    }
}
