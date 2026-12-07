import Foundation
import Combine
import Security
import CryptoKit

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
    private static let libraryUnlockKey = "bronze.libraryUnlocked"
    private static let libraryActivationURL = URL(string: "https://hookupdate7.up.railway.app/api/orangekey/library/activate")!
    @Published private(set) var libraryUnlocked = UserDefaults.standard.bool(forKey: libraryUnlockKey)
    @Published private(set) var categories: [BronzeCatalogCategory] = []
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

    var availableLibraryCategories: [BronzeCatalogCategory] {
        guard !libraryUnlocked else { return categories }
        return categories.map { category in
            var demo = category
            let sound = category.sounds.first { !$0.objectKey.isEmpty } ?? category.sounds.first
            demo.sounds = sound.map { [$0] } ?? []
            return demo
        }
    }

    func unlockLibrary(email: String, cpf: String) async throws {
        guard !libraryUnlocked else { return }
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
        UserDefaults.standard.set(true, forKey: Self.libraryUnlockKey)
        libraryUnlocked = true
    }

    private struct LibraryActivation: Decodable {
        let ok: Bool
        let libraryUnlocked: Bool?
        let error: String?
    }

    func sound(withID id: String) -> BronzeCatalogSound? {
        categories.lazy.compactMap { $0.sounds.first { $0.id == id } }.first
    }

    func loadCatalog() async {
        guard categories.isEmpty, !catalogBusy else { return }
        #if DEBUG && (targetEnvironment(simulator) || targetEnvironment(macCatalyst))
        if ProcessInfo.processInfo.environment["BRONZE_LIBRARY_UI_TEST"] == "1" {
            categories = [BronzeCatalogCategory(id: "fixture", name: "Pianos", visibleModule: nil,
                sounds: (0..<20).map { BronzeCatalogSound(id: "fixture-\($0)", name: "Piano \($0 + 1)", categoryID: "fixture",
                    objectKey: "fixture.sf2", version: 1, byteSize: 50_000_000, sha256: nil) })]
            return
        }
        #endif
        catalogBusy = true
        defer { catalogBusy = false }
        do {
            guard let file = Bundle.main.url(forResource: "InstrumentCatalog", withExtension: "json") else { throw BronzeNativeCatalog.Invalid.payload }
            categories = try await Task.detached(priority: .userInitiated) { try BronzeNativeCatalog.parse(Data(contentsOf: file)) }.value
        } catch {
            message = "Não foi possível ler a biblioteca instalada. \(error.localizedDescription)"
        }
    }
    func download(_ sound: BronzeCatalogSound, progress: @escaping @MainActor @Sendable (Int64, Int64) -> Void) async throws -> URL {
        guard libraryUnlocked || availableLibraryCategories.contains(where: { $0.sounds.contains { $0.id == sound.id } }) else {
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
        guard (200..<300).contains(http.statusCode) else { throw BronzeAPIError.response(http.statusCode, "O servidor do arquivo respondeu HTTP \(http.statusCode). Tente baixar novamente.") }
        let size = try temporary.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
        guard size > 12 else { throw BronzeAPIError.response(0, "O arquivo recebido está vazio ou incompleto.") }
        guard sound.byteSize.map({ $0 <= 0 || $0 == size }) ?? true else {
            throw BronzeAPIError.response(0, "O tamanho do arquivo recebido não confere com o catálogo. Atualize o catálogo e tente novamente.")
        }
        progress(Int64(size), Int64(size))
        let destination = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        var delivered = false
        defer { if !delivered { try? FileManager.default.removeItem(at: destination) } }
        let safeName = BronzeNativeBackup.fileName(user: sound.name).replacingOccurrences(of: ".bkbackup", with: ".sf2")
        let output = destination.appendingPathComponent(String(safeName.dropFirst(7)))
        // Hashing/copying SF2 must not block SwiftUI while it draws audio meters.
        let downloaded = try await Task.detached(priority: .utility) {
            let input = try FileHandle(forReadingFrom: temporary); defer { try? input.close() }
            let header = try input.read(upToCount: 12) ?? Data()
            guard header.count == 12, String(data: header.prefix(4), encoding: .ascii) == "RIFF",
                  String(data: header.suffix(4), encoding: .ascii) == "sfbk" else { throw BronzeAPIError.response(0, "O arquivo recebido não é um timbre SF2 válido.") }
            if let expected = sound.sha256, !expected.isEmpty {
                try input.seek(toOffset: 0); var hash = SHA256()
                while let data = try input.read(upToCount: 256 * 1024), !data.isEmpty { hash.update(data: data) }
                guard hash.finalize().map({ String(format: "%02x", $0) }).joined() == expected.lowercased() else { throw BronzeAPIError.response(0, "A integridade do arquivo não confere com o catálogo. Tente baixar novamente.") }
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
