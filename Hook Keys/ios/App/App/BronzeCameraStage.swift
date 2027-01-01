import AVFoundation
import Combine
import CoreImage
#if !targetEnvironment(macCatalyst)
import CoreMotion
#endif
import MetalKit
import Photos
import SwiftUI
import UIKit

// CAM (botão à direita do REC): a tela toda vira a câmera (frontal primeiro; dá
// para escolher qualquer câmera do aparelho, a qualidade e um filtro). Por cima
// ficam o teclado e o display de acordes do MIDI 1, cada um arrastável para
// qualquer lugar. O REC de dentro da câmera grava o vídeo com o áudio interno do
// Bronze Keys, usando as mesmas fontes da Config Rec. O vídeo sai como a tela:
// câmera com o filtro + teclado + display, sem os botões.

/// Posição e visibilidade do teclado e do display no CAM; valem enquanto o app estiver aberto.
/// Posição (centro em frações da tela, uma para a paisagem e outra para a vertical), visibilidade e zoom do
/// teclado e do display. Fica salvo (volta como estava ao abrir o app de novo) e vai no backup ("cameraLayout",
/// o mesmo formato da versão web).
final class BronzeCameraLayout {
    static let shared = BronzeCameraLayout()
    static let defaultsKey = "bronze.cam.layout"
    static let keyboardScales: ClosedRange<CGFloat> = 0.4...2
    static let chordScales: ClosedRange<CGFloat> = 0.5...3
    enum Box: String { case keyboard, chord }

    private var positions: [String: CGPoint] = [:]
    private var loading = false
    var showKeyboard = true { didSet { save() } }
    var showChords = true { didSet { save() } }
    /// Zoom do teclado e do display (pinça; no Mac, rolagem na alça do teclado e no display).
    var keyboardScale: CGFloat = 1 { didSet { save() } }
    var chordScale: CGFloat = 1 { didSet { save() } }

    private init() { reload() }

    /// Lê de novo o que está salvo (o backup pode ter trocado).
    func reload() {
        loading = true
        defer { loading = false }
        let value = Self.sanitized(UserDefaults.standard.dictionary(forKey: Self.defaultsKey) ?? [:])
        positions = [:]
        for (key, point) in value {
            if let point = point as? [String: Double], let x = point["x"], let y = point["y"] { positions[key] = CGPoint(x: x, y: y) }
        }
        showKeyboard = value["showKeyboard"] as? Bool ?? true
        showChords = value["showChords"] as? Bool ?? true
        keyboardScale = CGFloat(value["keyboardScale"] as? Double ?? 1)
        chordScale = CGFloat(value["chordScale"] as? Double ?? 1)
    }

    private static func key(_ box: Box, portrait: Bool) -> String { box.rawValue + (portrait ? "Portrait" : "Landscape") }

    func center(_ box: Box, portrait: Bool) -> CGPoint? { positions[Self.key(box, portrait: portrait)] }

    func setCenter(_ point: CGPoint, for box: Box, portrait: Bool) {
        positions[Self.key(box, portrait: portrait)] = CGPoint(x: min(1, max(0, point.x)), y: min(1, max(0, point.y)))
        save()
    }

    private func save() {
        guard !loading else { return }
        var value: [String: Any] = [
            "showKeyboard": showKeyboard, "showChords": showChords,
            "keyboardScale": Double(keyboardScale), "chordScale": Double(chordScale),
        ]
        for (key, point) in positions { value[key] = ["x": Double(point.x), "y": Double(point.y)] }
        UserDefaults.standard.set(value, forKey: Self.defaultsKey)
    }

    /// Só os campos conhecidos e dentro dos limites (salvo ou vindo do backup).
    static func sanitized(_ source: [String: Any]) -> [String: Any] { BronzePortableBackup.cameraLayout(source) }
}

/// Qualidade da gravação do CAM. Fica salva e vai no backup ("cameraQuality").
enum BronzeCameraQuality: String, CaseIterable {
    case hd720 = "720p", hd1080 = "1080p", uhd4K = "4K"
    static let defaultsKey = "bronze.cam.quality"
    static var saved: BronzeCameraQuality { UserDefaults.standard.string(forKey: defaultsKey).flatMap(Self.init(rawValue:)) ?? .hd1080 }
    var preset: AVCaptureSession.Preset {
        switch self {
        case .hd720: return .hd1280x720
        case .hd1080: return .hd1920x1080
        case .uhd4K: return .hd4K3840x2160
        }
    }
    var longSide: CGFloat { self == .hd720 ? 1280 : self == .hd1080 ? 1920 : 3840 }
    var bitRate: Int { self == .hd720 ? 6_000_000 : self == .hd1080 ? 12_000_000 : 40_000_000 }
}

/// Filtros do CAM, iguais em todas as versões: sépia, saturação, contraste e brilho
/// (as contas do filtro CSS) e uma cor por cima. Fica salvo e vai no backup ("cameraFilter").
struct BronzeCameraFilter: Equatable {
    let name: String
    var sepia = 0.0, saturation = 1.0, contrast = 1.0, brightness = 1.0
    var tint: (r: Double, g: Double, b: Double, a: Double)?
    static func == (a: Self, b: Self) -> Bool { a.name == b.name }

    static let defaultsKey = "bronze.cam.filter"
    static let all: [BronzeCameraFilter] = [
        .init(name: "Normal"),
        .init(name: "P&B", saturation: 0, contrast: 1.08),
        .init(name: "Noir", saturation: 0, contrast: 1.45, brightness: 0.92),
        .init(name: "Sépia", sepia: 0.85),
        .init(name: "Vívido", saturation: 1.6, contrast: 1.12, brightness: 1.03),
        .init(name: "Quente", saturation: 1.2, contrast: 1.04, brightness: 1.04, tint: (255, 140, 40, 0.12)),
        .init(name: "Frio", saturation: 0.95, contrast: 1.04, brightness: 1.04, tint: (40, 110, 255, 0.12)),
        .init(name: "Fade", saturation: 0.65, contrast: 0.82, brightness: 1.1),
        .init(name: "Neon", saturation: 1.3, contrast: 1.15, brightness: 0.98, tint: (192, 77, 255, 0.14)),
    ]
    static var saved: BronzeCameraFilter {
        let name = UserDefaults.standard.string(forKey: defaultsKey)
        return all.first { $0.name == name } ?? all[0]
    }

    /// Matriz 3x3 + deslocamento, na ordem sepia → saturate → contrast → brightness (como no CSS).
    private var matrix: (rows: [[Double]], bias: Double) {
        let s = 1 - sepia
        let sepiaM = [[0.393 + 0.607 * s, 0.769 - 0.769 * s, 0.189 - 0.189 * s],
                      [0.349 - 0.349 * s, 0.686 + 0.314 * s, 0.168 - 0.168 * s],
                      [0.272 - 0.272 * s, 0.534 - 0.534 * s, 0.131 + 0.869 * s]]
        let v = saturation
        let saturateM = [[0.213 + 0.787 * v, 0.715 - 0.715 * v, 0.072 - 0.072 * v],
                         [0.213 - 0.213 * v, 0.715 + 0.285 * v, 0.072 - 0.072 * v],
                         [0.213 - 0.213 * v, 0.715 - 0.715 * v, 0.072 + 0.928 * v]]
        func multiply(_ a: [[Double]], _ b: [[Double]]) -> [[Double]] {
            (0..<3).map { i in (0..<3).map { j in (0..<3).reduce(0) { $0 + a[i][$1] * b[$1][j] } } }
        }
        let color = multiply(saturateM, sepiaM)
        // contrast: c·x + (0.5 − 0.5c); depois brightness: ·b.
        let rows = color.map { $0.map { $0 * contrast * brightness } }
        return (rows, (0.5 - 0.5 * contrast) * brightness)
    }

    func apply(to image: CIImage) -> CIImage {
        guard name != "Normal" else { return image }
        let (rows, bias) = matrix
        let extent = image.extent
        // As contas do CSS são feitas em sRGB.
        var result = image.applyingFilter("CILinearToSRGBToneCurve").applyingFilter("CIColorMatrix", parameters: [
            "inputRVector": CIVector(x: rows[0][0], y: rows[0][1], z: rows[0][2], w: 0),
            "inputGVector": CIVector(x: rows[1][0], y: rows[1][1], z: rows[1][2], w: 0),
            "inputBVector": CIVector(x: rows[2][0], y: rows[2][1], z: rows[2][2], w: 0),
            "inputAVector": CIVector(x: 0, y: 0, z: 0, w: 1),
            "inputBiasVector": CIVector(x: bias, y: bias, z: bias, w: 0),
        ]).applyingFilter("CIColorClamp")
        if let tint {
            let color = CIImage(color: CIColor(red: tint.r / 255 * tint.a, green: tint.g / 255 * tint.a, blue: tint.b / 255 * tint.a, alpha: tint.a))
            result = color.cropped(to: extent).composited(over: result)
        }
        return result.applyingFilter("CISRGBToneCurveToLinear").cropped(to: extent)
    }
}

final class BronzeCameraController: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate,
                                    AVCaptureAudioDataOutputSampleBufferDelegate {
    enum Access { case unknown, granted, denied, unavailable }
    static let microphoneDefaultsKey = "bronze.cam.mic"
    @Published private(set) var access: Access = .unknown
    @Published private(set) var cameraNames: [String] = []
    @Published private(set) var cameraIndex = 0
    @Published private(set) var qualities: [BronzeCameraQuality] = []
    @Published private(set) var quality = BronzeCameraQuality.saved
    @Published private(set) var filter = BronzeCameraFilter.saved
    @Published private(set) var recording = false
    @Published private(set) var finishing = false
    @Published private(set) var recordStart: Date?
    /// Microfone na gravação (fica salvo e vai no backup como "cameraMic").
    @Published private(set) var microphone = UserDefaults.standard.bool(forKey: BronzeCameraController.microphoneDefaultsKey)
    @Published var microphoneDenied = false
    /// Entradas de microfone (aparelho e placa de áudio) e a escolhida. O padrão é o microfone do aparelho:
    /// com uma placa ligada, o sistema passaria a gravar da entrada da placa.
    @Published private(set) var microphoneInputs: [BronzeMicInput] = []
    @Published private(set) var microphoneInputID: String?
    static let microphoneInputDefaultsKey = "bronze.cam.micInput"
    /// O motor abre a sessão de áudio para a entrada (main).
    var prepareMicrophone: ((Bool) -> Void)?
    private var inputObservers: [NSObjectProtocol] = []

    let session = AVCaptureSession()
    /// Prévia na tela: os mesmos quadros (com o filtro) que vão para o vídeo.
    weak var preview: BronzeCameraPreview?
    private let queue = DispatchQueue(label: "bronze.camera")
    private let output = AVCaptureVideoDataOutput()
    private let audioOutput = AVCaptureAudioDataOutput()
    private var audioInput: AVCaptureDeviceInput?
    private var micFile: BronzeMicFile?
    private var devices: [AVCaptureDevice] = []
    private var input: AVCaptureDeviceInput?
    private var orientation: AVCaptureVideoOrientation?
    private var activeFilter = BronzeCameraFilter.saved

    // Gravação (fila da câmera).
    private var writer: AVAssetWriter?
    private var writerInput: AVAssetWriterInput?
    private var adaptor: AVAssetWriterInputPixelBufferAdaptor?
    private var videoStart: CMTime?
    private var renderSize: CGSize = .zero
    private var stageSize: CGSize = .zero
    /// Celular deitado (a tela continua em pé): a imagem gira este ângulo para o vídeo sair na horizontal.
    private var turn: CGFloat = 0
    private var folder: URL?
    private var audioStartHost = CMTime.zero
    private let overlayLock = NSLock()
    private var overlays: [(time: CMTime, items: [(image: CIImage, frame: CGRect)])] = []
    private lazy var context = CIContext(options: [.cacheIntermediates: false])
    private let colorSpace = CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB()

    func start() {
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized: configure()
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .video) { granted in
                DispatchQueue.main.async { granted ? self.configure() : (self.access = .denied) }
            }
        default: access = .denied
        }
    }

    func stop() {
        queue.async {
            if self.session.isRunning { self.session.stopRunning() }
            self.attachMicrophone(nil)
        }
        if microphone {
            releaseMicrophoneInputs()
            prepareMicrophone?(false)
        }
    }

    /// Liga ou desliga o microfone (não durante a gravação). Pede a permissão na primeira vez.
    func setMicrophone(_ on: Bool) {
        guard !recording, !finishing else { return }
        guard on else { applyMicrophone(false); return }
        switch AVCaptureDevice.authorizationStatus(for: .audio) {
        case .authorized: applyMicrophone(true)
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .audio) { granted in
                DispatchQueue.main.async { granted ? self.applyMicrophone(true) : (self.microphoneDenied = true) }
            }
        default: microphoneDenied = true
        }
    }

    private func applyMicrophone(_ on: Bool) {
        if on != microphone { UserDefaults.standard.set(on, forKey: Self.microphoneDefaultsKey) }
        microphone = on
        if !on { releaseMicrophoneInputs() }
        prepareMicrophone?(on)
        guard on else { queue.async { self.attachMicrophone(nil) }; return }
        observeMicrophoneInputs()
        refreshMicrophoneInputs()
    }

    /// Troca entre o microfone do aparelho e a entrada da placa (fica salvo como "aparelho" ou "placa").
    func selectMicrophoneInput(_ id: String) {
        guard microphone, !recording, !finishing, let input = microphoneInputs.first(where: { $0.id == id }) else { return }
        UserDefaults.standard.set(input.builtIn ? "device" : "external", forKey: Self.microphoneInputDefaultsKey)
        refreshMicrophoneInputs(reattach: true)
    }

    /// Lista as entradas, escolhe a salva (o aparelho por padrão) e liga o microfone nela (main).
    private func refreshMicrophoneInputs(reattach: Bool = false) {
        guard microphone else { return }
        let external = UserDefaults.standard.string(forKey: Self.microphoneInputDefaultsKey) == "external"
        #if targetEnvironment(macCatalyst)
        let devices = Self.microphoneDevices()
        microphoneInputs = devices.map {
            BronzeMicInput(id: $0.uniqueID, name: $0.deviceType == .builtInMicrophone ? "Microfone do Mac" : $0.localizedName,
                           builtIn: $0.deviceType == .builtInMicrophone)
        }
        let pick = microphoneInputs.first { $0.builtIn != external } ?? microphoneInputs.first
        microphoneInputID = pick?.id
        let device = pick.flatMap { AVCaptureDevice(uniqueID: $0.id) } ?? AVCaptureDevice.default(for: .audio)
        queue.async { self.attachMicrophone(device, force: reattach) }
        #else
        // No iPhone e no iPad a câmera grava da entrada da sessão de áudio: escolhe a porta preferida.
        let audio = AVAudioSession.sharedInstance()
        let ports = audio.availableInputs ?? []
        microphoneInputs = ports.map {
            BronzeMicInput(id: $0.uid, name: $0.portType == .builtInMic ? "Microfone do aparelho" : $0.portName,
                           builtIn: $0.portType == .builtInMic)
        }
        let pick = ports.first { ($0.portType == .builtInMic) != external } ?? ports.first
        if let pick, audio.preferredInput?.uid != pick.uid { requestInput(pick) }
        microphoneInputID = pick?.uid
        // O motor reabre a sessão em toda troca de rota: ele pede esta entrada de novo cada vez.
        HookKeysNativeEngine.setPreferredMicrophoneInput(pick?.uid)
        routeRetries = 0
        let device = AVCaptureDevice.default(for: .audio)
        queue.async { self.attachMicrophone(device, force: reattach) }
        #endif
    }

    #if !targetEnvironment(macCatalyst)
    /// A rota do iOS muda um pouco depois de escolher a entrada (e o motor reabre o som): confere se a entrada
    /// é a escolhida. Só religa o microfone da câmera se ele parou de receber áudio na troca (religar à toa
    /// também mexe na rota).
    private var settleTask: DispatchWorkItem?
    private func settleMicrophoneRoute() {
        settleTask?.cancel()
        let task = DispatchWorkItem { [weak self] in
            guard let self, self.microphone, !self.recording, !self.finishing else { return }
            self.ensureMicrophoneRoute()
            let device = AVCaptureDevice.default(for: .audio)
            self.queue.async { self.attachMicrophone(device, force: CACurrentMediaTime() - self.lastAudioAt > 0.4) }
        }
        settleTask = task
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.5, execute: task)
    }

    /// Pede a entrada à sessão e ao motor (main).
    private func requestInput(_ port: AVAudioSessionPortDescription) {
        HookKeysNativeEngine.setPreferredMicrophoneInput(port.uid)
        try? AVAudioSession.sharedInstance().setPreferredInput(port)
    }

    /// Se a rota não está na entrada escolhida, pede de novo (main). No máximo 3 vezes seguidas: se o iOS
    /// recusar, não fica pedindo sem parar (cada pedido muda a rota de novo).
    private var routeRetries = 0
    private func ensureMicrophoneRoute() {
        guard microphone, let id = microphoneInputID else { return }
        let audio = AVAudioSession.sharedInstance()
        if audio.currentRoute.inputs.contains(where: { $0.uid == id }) { routeRetries = 0; return }
        guard routeRetries < 3, let port = audio.availableInputs?.first(where: { $0.uid == id }) else { return }
        routeRetries += 1
        requestInput(port)
    }
    #endif

    /// Placa ligada ou desligada com a câmera aberta: refaz a lista e volta para a entrada escolhida.
    private func observeMicrophoneInputs() {
        guard inputObservers.isEmpty else { return }
        let center = NotificationCenter.default
        let refresh: (Notification) -> Void = { [weak self] _ in
            DispatchQueue.main.async {
                guard let self, self.microphone, !self.recording, !self.finishing else { return }
                self.refreshMicrophoneInputs(reattach: true)
            }
        }
        #if targetEnvironment(macCatalyst)
        inputObservers = [
            center.addObserver(forName: .AVCaptureDeviceWasConnected, object: nil, queue: nil, using: refresh),
            center.addObserver(forName: .AVCaptureDeviceWasDisconnected, object: nil, queue: nil, using: refresh),
        ]
        #else
        inputObservers = [center.addObserver(forName: AVAudioSession.routeChangeNotification, object: nil, queue: nil) { [weak self] note in
            let raw = note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt
            let reason = raw.flatMap(AVAudioSession.RouteChangeReason.init(rawValue:))
            if reason == .newDeviceAvailable || reason == .oldDeviceUnavailable { refresh(note); return }
            DispatchQueue.main.async { self?.settleMicrophoneRoute() }
        }]
        #endif
    }

    private func releaseMicrophoneInputs() {
        inputObservers.forEach(NotificationCenter.default.removeObserver)
        inputObservers = []
        microphoneInputs = []
        microphoneInputID = nil
        #if !targetEnvironment(macCatalyst)
        HookKeysNativeEngine.setPreferredMicrophoneInput(nil)
        try? AVAudioSession.sharedInstance().setPreferredInput(nil)
        #endif
    }

    #if targetEnvironment(macCatalyst)
    private static func microphoneDevices() -> [AVCaptureDevice] {
        var types: [AVCaptureDevice.DeviceType] = [.builtInMicrophone]
        if #available(macCatalyst 17.0, *) { types.append(.microphone) }
        var found = AVCaptureDevice.DiscoverySession(deviceTypes: types, mediaType: .audio, position: .unspecified).devices
        // Antes do macOS 14 a busca só acha o microfone do Mac: a entrada padrão do sistema (a placa) entra também.
        if let system = AVCaptureDevice.default(for: .audio), !found.contains(where: { $0.uniqueID == system.uniqueID }) {
            found.append(system)
        }
        return found.filter { $0.deviceType == .builtInMicrophone } + found.filter { $0.deviceType != .builtInMicrophone }
    }
    #endif

    /// Fila da câmera. nil desliga o microfone.
    private func attachMicrophone(_ device: AVCaptureDevice?, force: Bool = false) {
        if !force, audioInput?.device.uniqueID == device?.uniqueID, (audioInput == nil) == (device == nil) { return }
        session.beginConfiguration()
        if let audioInput { session.removeInput(audioInput) }
        audioInput = nil
        if let device, let next = try? AVCaptureDeviceInput(device: device), session.canAddInput(next) {
            session.addInput(next)
            audioInput = next
        }
        session.commitConfiguration()
    }
    /// Último pedaço de áudio do microfone (fila da câmera).
    private var lastAudioAt: CFTimeInterval = 0

    private func configure() {
        var types: [AVCaptureDevice.DeviceType] = [.builtInWideAngleCamera]
        #if !targetEnvironment(macCatalyst)
        types += [.builtInUltraWideCamera, .builtInTelephotoCamera]
        #endif
        if #available(iOS 17.0, macCatalyst 17.0, *) { types.append(.external) }
        let found = AVCaptureDevice.DiscoverySession(deviceTypes: types, mediaType: .video, position: .unspecified).devices
        // A frontal primeiro; no Mac a câmera do próprio Mac e depois as externas.
        devices = found.filter { $0.position == .front } + found.filter { $0.position != .front }
        guard !devices.isEmpty else { access = .unavailable; return }
        access = .granted
        cameraNames = devices.map(\.localizedName)
        // A sessão de áudio é do motor: a câmera não mexe nela.
        session.automaticallyConfiguresApplicationAudioSession = false
        queue.async { [self] in
            session.beginConfiguration()
            audioOutput.setSampleBufferDelegate(self, queue: queue)
            if session.canAddOutput(audioOutput) { session.addOutput(audioOutput) }
            output.alwaysDiscardsLateVideoFrames = true
            output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA]
            output.setSampleBufferDelegate(self, queue: queue)
            if session.canAddOutput(output) { session.addOutput(output) }
            session.commitConfiguration()
            useDevice(at: 0, quality: quality)
            session.startRunning()
        }
        if microphone { setMicrophone(true) }
    }

    func selectCamera(_ index: Int) {
        guard devices.indices.contains(index), !recording, !finishing else { return }
        let quality = self.quality
        queue.async { [self] in useDevice(at: index, quality: quality) }
    }

    func selectQuality(_ next: BronzeCameraQuality) {
        guard !recording, !finishing else { return }
        UserDefaults.standard.set(next.rawValue, forKey: BronzeCameraQuality.defaultsKey)
        quality = next
        let index = cameraIndex
        queue.async { [self] in if devices.indices.contains(index) { useDevice(at: index, quality: next) } }
    }

    func selectFilter(_ next: BronzeCameraFilter) {
        UserDefaults.standard.set(next.name, forKey: BronzeCameraFilter.defaultsKey)
        filter = next
        queue.async { self.activeFilter = next }
    }

    /// Fila da câmera.
    private func useDevice(at index: Int, quality wanted: BronzeCameraQuality) {
        let device = devices[index]
        session.beginConfiguration()
        if let input { session.removeInput(input) }
        input = nil
        if let next = try? AVCaptureDeviceInput(device: device), session.canAddInput(next) {
            session.addInput(next)
            input = next
        }
        // Só as qualidades que esta câmera tem; se a escolhida não existir, fica a maior abaixo dela.
        let supported = BronzeCameraQuality.allCases.filter { device.supportsSessionPreset($0.preset) && session.canSetSessionPreset($0.preset) }
        let quality = supported.contains(wanted) ? wanted : (supported.last { $0.longSide < wanted.longSide } ?? supported.first)
        session.sessionPreset = quality?.preset ?? .high
        let mirror = device.position != .back
        if let connection = output.connection(with: .video) {
            if let orientation, connection.isVideoOrientationSupported { connection.videoOrientation = orientation }
            if connection.isVideoMirroringSupported {
                connection.automaticallyAdjustsVideoMirroring = false
                connection.isVideoMirrored = mirror
            }
            #if !targetEnvironment(macCatalyst)
            // Estabilização padrão: a de menor atraso (a prévia e a gravação saem desta mesma imagem).
            if connection.isVideoStabilizationSupported {
                connection.preferredVideoStabilizationMode = device.activeFormat.isVideoStabilizationModeSupported(.standard) ? .standard : .auto
            }
            #endif
        }
        session.commitConfiguration()
        DispatchQueue.main.async {
            self.cameraIndex = index
            self.qualities = supported
            if let quality { self.quality = quality }
        }
    }

    /// A imagem fica de pé como a tela (iPad e iPhone giram).
    func setOrientation(_ next: AVCaptureVideoOrientation) {
        queue.async { [self] in
            guard orientation != next else { return }
            orientation = next
            if let connection = output.connection(with: .video), connection.isVideoOrientationSupported {
                connection.videoOrientation = next
            }
        }
    }

    /// Teclado e display como estão na tela, para entrar no vídeo. Guarda meio segundo de histórico: com a
    /// estabilização o quadro da câmera chega atrasado e recebe o teclado do instante em que foi filmado.
    func setOverlays(_ next: [(image: CIImage, frame: CGRect)]) {
        let now = CMClockGetTime(CMClockGetHostTimeClock())
        overlayLock.lock()
        if next.isEmpty {
            overlays = []
        } else {
            overlays.append((now, next))
            let limit = CMTimeSubtract(now, CMTime(value: 1, timescale: 2))
            while overlays.count > 1, overlays[1].time <= limit { overlays.removeFirst() }
        }
        overlayLock.unlock()
    }

    /// O teclado e o display de quando o quadro foi filmado (relógio do sistema).
    private func overlays(at time: CMTime) -> [(image: CIImage, frame: CGRect)] {
        overlayLock.lock(); defer { overlayLock.unlock() }
        return (overlays.last { $0.time <= time } ?? overlays.first)?.items ?? []
    }

    // MARK: Gravação

    @MainActor
    /// `stage` é a área do teclado e do display como a pessoa vê (deitada quando o celular está deitado);
    /// `turn` é quanto essa área está girada na tela.
    func startRecording(stage: CGSize, turn: CGFloat = 0, startAudio: (URL) -> Bool) -> Bool {
        guard !recording, !finishing, access == .granted, stage.width > 0, stage.height > 0 else { return false }
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("BronzeCam-\(UUID().uuidString)", isDirectory: true)
        guard (try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)) != nil else { return false }
        // Vídeo do formato da tela, com o lado maior na qualidade escolhida.
        let scale = quality.longSide / max(stage.width, stage.height)
        let size = CGSize(width: CGFloat(Int(stage.width * scale / 2) * 2), height: CGFloat(Int(stage.height * scale / 2) * 2))
        guard let writer = try? AVAssetWriter(outputURL: folder.appendingPathComponent("video.mov"), fileType: .mov) else { return false }
        let input = AVAssetWriterInput(mediaType: .video, outputSettings: [
            AVVideoCodecKey: AVVideoCodecType.h264,
            AVVideoWidthKey: Int(size.width), AVVideoHeightKey: Int(size.height),
            AVVideoCompressionPropertiesKey: [AVVideoAverageBitRateKey: quality.bitRate,
                                              AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel],
        ])
        input.expectsMediaDataInRealTime = true
        guard writer.canAdd(input) else { return false }
        writer.add(input)
        #if !targetEnvironment(macCatalyst)
        ensureMicrophoneRoute()
        #endif
        // Microfone ligado: vai para um arquivo mono à parte (mesmo relógio da câmera), de qualquer entrada.
        let micFile = microphone && queue.sync(execute: { audioInput != nil }) ? BronzeMicFile(url: folder.appendingPathComponent("mic.caf")) : nil
        let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: input, sourcePixelBufferAttributes: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: Int(size.width), kCVPixelBufferHeightKey as String: Int(size.height),
            kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
        ])
        audioStartHost = CMClockGetTime(CMClockGetHostTimeClock())
        guard startAudio(folder.appendingPathComponent("audio.wav")) else {
            try? FileManager.default.removeItem(at: folder)
            return false
        }
        queue.sync {
            self.writer = writer; self.writerInput = input; self.adaptor = adaptor; self.micFile = micFile
            self.videoStart = nil; self.renderSize = size; self.stageSize = stage; self.folder = folder; self.turn = turn
        }
        recording = true
        recordStart = Date()
        return true
    }

    /// Para o vídeo e o áudio e junta os dois num MP4 (vídeo H.264 + áudio AAC).
    @MainActor
    func stopRecording(stopAudio: () -> Void, done: @escaping (URL?) -> Void) {
        guard recording else { return }
        stopAudio()
        recording = false
        recordStart = nil
        finishing = true
        let audioStart = audioStartHost
        let clock: CMClock?
        if #available(iOS 15.4, macCatalyst 15.4, *) { clock = session.synchronizationClock } else { clock = session.masterClock }
        queue.async { [self] in
            let writer = self.writer, input = self.writerInput, start = self.videoStart, folder = self.folder
            let mic = self.micFile?.finish()
            self.writer = nil; self.writerInput = nil; self.adaptor = nil; self.videoStart = nil; self.folder = nil; self.micFile = nil
            setOverlays([])
            let finish: (URL?) -> Void = { url in
                DispatchQueue.main.async {
                    self.finishing = false
                    if url == nil, let folder { try? FileManager.default.removeItem(at: folder) }
                    done(url)
                }
            }
            guard let writer, let input, let start, let folder, writer.status == .writing else {
                writer?.cancelWriting()
                finish(nil)
                return
            }
            input.markAsFinished()
            writer.finishWriting {
                guard writer.status == .completed else { finish(nil); return }
                // Quanto o vídeo começou depois do áudio (relógio do sistema).
                let videoHost = clock.map { CMSyncConvertTime(start, from: $0, to: CMClockGetHostTimeClock()) } ?? start
                let offset = CMTimeGetSeconds(CMTimeSubtract(videoHost, audioStart))
                let stamp = DateFormatter.bronzeCameraName.string(from: Date())
                let output = folder.appendingPathComponent("Bronze Keys \(stamp).mp4")
                // O microfone começa no primeiro pedaço depois do primeiro quadro.
                let micOffset = mic.map { CMTimeGetSeconds(CMTimeSubtract($0.start, start)) } ?? 0
                BronzeCameraMux.run(video: writer.outputURL, audio: folder.appendingPathComponent("audio.wav"),
                                    offset: offset.isFinite ? offset : 0,
                                    mic: mic.map { ($0.url, micOffset.isFinite ? max(0, micOffset) : 0) },
                                    output: output) { ok in finish(ok ? output : nil) }
            }
        }
    }

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        if output === audioOutput {
            lastAudioAt = CACurrentMediaTime()
            // Microfone: só depois do primeiro quadro (o vídeo começa nele).
            guard let writer, let micFile, let start = videoStart, writer.status == .writing,
                  CMSampleBufferGetPresentationTimeStamp(sampleBuffer) >= start else { return }
            micFile.append(sampleBuffer)
            return
        }
        guard let pixels = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        let camera = activeFilter.apply(to: CIImage(cvPixelBuffer: pixels))
        preview?.show(camera)
        guard let writer, let input = writerInput, let adaptor else { return }
        let time = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
        if videoStart == nil {
            guard writer.status == .unknown, writer.startWriting() else { return }
            writer.startSession(atSourceTime: time)
            videoStart = time
        }
        guard writer.status == .writing, input.isReadyForMoreMediaData, let pool = adaptor.pixelBufferPool else { return }
        var target: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil, pool, &target)
        guard let target else { return }
        context.render(compose(camera, at: hostTime(time)), to: target, bounds: CGRect(origin: .zero, size: renderSize), colorSpace: colorSpace)
        adaptor.append(target, withPresentationTime: time)
    }

    /// Câmera preenchendo o quadro (como a prévia) e por cima o teclado e o display.
    /// Hora do quadro no relógio do sistema (o mesmo do histórico do teclado).
    private func hostTime(_ time: CMTime) -> CMTime {
        let clock: CMClock?
        if #available(iOS 15.4, macCatalyst 15.4, *) { clock = session.synchronizationClock } else { clock = session.masterClock }
        return clock.map { CMSyncConvertTime(time, from: $0, to: CMClockGetHostTimeClock()) } ?? time
    }

    private func compose(_ camera: CIImage, at time: CMTime) -> CIImage {
        var frame: CIImage
        if turn == 0 {
            frame = BronzeCameraPreview.fill(camera, into: renderSize)
        } else {
            // A câmera como está na tela (em pé) e girada para ficar de pé para quem vê o celular deitado.
            let screen = BronzeCameraPreview.fill(camera, into: CGSize(width: renderSize.height, height: renderSize.width))
            let turned = screen.transformed(by: CGAffineTransform(rotationAngle: turn))
            frame = turned.transformed(by: CGAffineTransform(translationX: -turned.extent.minX, y: -turned.extent.minY))
        }
        let current = overlays(at: time)
        let k = renderSize.width / max(1, stageSize.width)
        for overlay in current {
            let image = overlay.image
            let sx = overlay.frame.width * k / max(1, image.extent.width)
            let sy = overlay.frame.height * k / max(1, image.extent.height)
            // Core Image conta de baixo para cima; a tela, de cima para baixo.
            let placed = image.transformed(by: CGAffineTransform(translationX: -image.extent.minX, y: -image.extent.minY)
                .concatenating(CGAffineTransform(scaleX: sx, y: sy))
                .concatenating(CGAffineTransform(translationX: overlay.frame.minX * k, y: renderSize.height - overlay.frame.maxY * k)))
            frame = placed.composited(over: frame)
        }
        return frame.cropped(to: CGRect(origin: .zero, size: renderSize))
    }
}

/// Prévia em Metal: desenha o quadro mais novo da câmera, já com o filtro, preenchendo a tela.
final class BronzeCameraPreview: MTKView {
    private let lock = NSLock()
    private var latest: CIImage?
    private var fresh = false
    private lazy var commandQueue = device?.makeCommandQueue()
    private lazy var renderer: CIContext? = device.map { CIContext(mtlDevice: $0, options: [.cacheIntermediates: false]) }
    private let colorSpace = CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB()

    init() {
        super.init(frame: .zero, device: MTLCreateSystemDefaultDevice())
        framebufferOnly = false
        colorPixelFormat = .bgra8Unorm
        preferredFramesPerSecond = 30
        backgroundColor = .black
        isUserInteractionEnabled = false
    }

    required init(coder: NSCoder) { fatalError("BronzeCameraPreview não usa storyboard") }

    static func fill(_ image: CIImage, into size: CGSize) -> CIImage {
        let extent = image.extent
        let scale = max(size.width / max(1, extent.width), size.height / max(1, extent.height))
        return image.transformed(by: CGAffineTransform(translationX: -extent.minX, y: -extent.minY)
            .concatenating(CGAffineTransform(scaleX: scale, y: scale))
            .concatenating(CGAffineTransform(translationX: (size.width - extent.width * scale) / 2,
                                             y: (size.height - extent.height * scale) / 2)))
    }

    func show(_ image: CIImage) {
        lock.lock(); latest = image; fresh = true; lock.unlock()
    }

    override func draw(_ rect: CGRect) {
        lock.lock(); let image = latest; let isNew = fresh; fresh = false; lock.unlock()
        guard isNew, let image, let renderer, let drawable = currentDrawable, let buffer = commandQueue?.makeCommandBuffer() else { return }
        let size = drawableSize
        let frame = Self.fill(image, into: size).composited(over: CIImage(color: .black)).cropped(to: CGRect(origin: .zero, size: size))
        let destination = CIRenderDestination(mtlTexture: drawable.texture, commandBuffer: buffer)
        destination.colorSpace = colorSpace
        destination.isFlipped = true
        _ = try? renderer.startTask(toRender: frame, to: destination)
        buffer.present(drawable)
        buffer.commit()
    }
}

extension DateFormatter {
    static let bronzeCameraName: DateFormatter = {
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyy-MM-dd HH.mm.ss"
        return format
    }()
}

/// Junta o vídeo (copiado como está) com o WAV do motor convertido para AAC.
/// Uma entrada de microfone: a do aparelho ou a de uma placa de áudio.
struct BronzeMicInput: Hashable {
    let id: String
    let name: String
    let builtIn: Bool
}

/// Grava o microfone num arquivo mono 48 kHz. Aceita qualquer formato de entrada (o microfone do aparelho
/// ou uma placa com vários canais): os canais com sinal são somados, os vazios não baixam o volume.
final class BronzeMicFile {
    private let url: URL
    private var start: CMTime?
    private var file: AVAudioFile?
    private var source: AVAudioFormat?
    private var converter: AVAudioConverter?
    private let target = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48_000, channels: 1, interleaved: false)!
    init(url: URL) { self.url = url }

    func append(_ sample: CMSampleBuffer) {
        let frames = CMSampleBufferGetNumSamples(sample)
        guard frames > 0, let description = CMSampleBufferGetFormatDescription(sample) else { return }
        let format = AVAudioFormat(cmAudioFormatDescription: description)
        if source != format {
            source = format
            converter = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48_000, channels: format.channelCount, interleaved: false)
                .flatMap { AVAudioConverter(from: format, to: $0) }
        }
        guard let converter else { return }
        guard let input = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(frames)) else { return }
        input.frameLength = AVAudioFrameCount(frames)
        guard CMSampleBufferCopyPCMDataIntoAudioBufferList(sample, at: 0, frameCount: Int32(frames),
                                                           into: input.mutableAudioBufferList) == noErr else { return }
        let capacity = AVAudioFrameCount((Double(frames) * 48_000 / max(1, format.sampleRate)).rounded(.up)) + 64
        guard let wide = AVAudioPCMBuffer(pcmFormat: converter.outputFormat, frameCapacity: capacity) else { return }
        var fed = false
        var error: NSError?
        let status = converter.convert(to: wide, error: &error) { _, state in
            if fed { state.pointee = .noDataNow; return nil }
            fed = true
            state.pointee = .haveData
            return input
        }
        guard status != .error, wide.frameLength > 0, let lanes = wide.floatChannelData else { return }
        if file == nil {
            file = try? AVAudioFile(forWriting: url, settings: target.settings, commonFormat: .pcmFormatFloat32, interleaved: false)
        }
        guard let file, let mono = AVAudioPCMBuffer(pcmFormat: target, frameCapacity: wide.frameLength),
              let out = mono.floatChannelData?[0] else { return }
        let count = Int(wide.frameLength)
        let channels = Int(wide.format.channelCount)
        // Canal vazio (nada ligado naquela entrada da placa) não entra na média.
        var active = 0
        for lane in 0..<channels {
            var energy: Float = 0
            for frame in 0..<count { energy += lanes[lane][frame] * lanes[lane][frame] }
            if (energy / Float(count)).squareRoot() > 0.0005 { active += 1 }
        }
        let gain = 1 / Float(max(1, active))
        for frame in 0..<count {
            var sum: Float = 0
            for lane in 0..<channels { sum += lanes[lane][frame] }
            out[frame] = max(-1, min(1, sum * gain))
        }
        mono.frameLength = wide.frameLength
        guard (try? file.write(from: mono)) != nil else { return }
        if start == nil { start = CMSampleBufferGetPresentationTimeStamp(sample) }
    }

    /// Fecha o arquivo. nil se nada foi gravado.
    func finish() -> (url: URL, start: CMTime)? {
        file = nil
        guard let start else { return nil }
        return (url, start)
    }
}

enum BronzeCameraMux {
    static func run(video: URL, audio: URL, offset: Double, mic: (url: URL, offset: Double)?, output: URL,
                    done: @escaping (Bool) -> Void) {
        let videoAsset = AVURLAsset(url: video)
        let audioAsset = AVURLAsset(url: audio)
        let micAsset = mic.map { AVURLAsset(url: $0.url) }
        // A faixa só guarda uma referência fraca ao arquivo: sem segurar os três até o fim, o iOS solta o do
        // microfone antes de copiar e ele não entra no vídeo.
        let keep = (videoAsset, audioAsset, micAsset)
        guard let videoTrack = videoAsset.tracks(withMediaType: .video).first else { done(false); return }
        let duration = videoAsset.duration
        let composition = AVMutableComposition()
        guard let compositionVideo = composition.addMutableTrack(withMediaType: .video, preferredTrackID: kCMPersistentTrackID_Invalid),
              (try? compositionVideo.insertTimeRange(CMTimeRange(start: .zero, duration: duration), of: videoTrack, at: .zero)) != nil
        else { done(false); return }
        var compositionAudio: [AVMutableCompositionTrack] = []
        // Microfone (arquivo mono à parte): entra no ponto em que começou depois do primeiro quadro.
        if let mic, let micTrack = micAsset?.tracks(withMediaType: .audio).first,
           let track = composition.addMutableTrack(withMediaType: .audio, preferredTrackID: kCMPersistentTrackID_Invalid) {
            let at = CMTime(seconds: mic.offset, preferredTimescale: 48_000)
            let length = CMTimeMinimum(micTrack.timeRange.duration, CMTimeSubtract(duration, at))
            if length > .zero, (try? track.insertTimeRange(CMTimeRange(start: micTrack.timeRange.start, duration: length), of: micTrack, at: at)) != nil {
                compositionAudio.append(track)
            } else {
                composition.removeTrack(track)
            }
        }
        if let audioTrack = audioAsset.tracks(withMediaType: .audio).first,
           let track = composition.addMutableTrack(withMediaType: .audio, preferredTrackID: kCMPersistentTrackID_Invalid) {
            let shift = CMTime(seconds: abs(offset), preferredTimescale: 48_000)
            // O áudio começa um pouco antes do primeiro quadro: corta esse pedaço; se começou depois, espera.
            let source = offset >= 0 ? shift : .zero
            let at = offset >= 0 ? CMTime.zero : shift
            let length = CMTimeMinimum(CMTimeSubtract(audioAsset.duration, source), CMTimeSubtract(duration, at))
            if length > .zero, (try? track.insertTimeRange(CMTimeRange(start: source, duration: length), of: audioTrack, at: at)) != nil {
                compositionAudio.append(track)
            } else {
                composition.removeTrack(track)
            }
        }
        guard let reader = try? AVAssetReader(asset: composition),
              let writer = try? AVAssetWriter(outputURL: output, fileType: .mp4) else { done(false); return }
        let videoOut = AVAssetReaderTrackOutput(track: compositionVideo, outputSettings: nil)
        guard reader.canAdd(videoOut) else { done(false); return }
        reader.add(videoOut)
        let videoIn = AVAssetWriterInput(mediaType: .video, outputSettings: nil,
                                         sourceFormatHint: (videoTrack.formatDescriptions.first as! CMFormatDescription))
        videoIn.transform = videoTrack.preferredTransform
        writer.add(videoIn)
        var pairs: [(AVAssetReaderOutput, AVAssetWriterInput)] = [(videoOut, videoIn)]
        if !compositionAudio.isEmpty {
            // Áudio do Bronze Keys e microfone misturados numa faixa só.
            let audioOut = AVAssetReaderAudioMixOutput(audioTracks: compositionAudio, audioSettings: [
                AVFormatIDKey: kAudioFormatLinearPCM, AVLinearPCMBitDepthKey: 16, AVLinearPCMIsFloatKey: false,
                AVLinearPCMIsBigEndianKey: false, AVLinearPCMIsNonInterleaved: false,
                AVSampleRateKey: 48_000, AVNumberOfChannelsKey: 2,
            ])
            let audioIn = AVAssetWriterInput(mediaType: .audio, outputSettings: [
                AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: 48_000, AVNumberOfChannelsKey: 2, AVEncoderBitRateKey: 192_000,
            ])
            if reader.canAdd(audioOut), writer.canAdd(audioIn) {
                reader.add(audioOut)
                writer.add(audioIn)
                pairs.append((audioOut, audioIn))
            }
        }
        guard reader.startReading(), writer.startWriting() else { reader.cancelReading(); done(false); return }
        writer.startSession(atSourceTime: .zero)
        let group = DispatchGroup()
        for (index, pair) in pairs.enumerated() {
            let (readerOutput, writerInput) = pair
            let lane = DispatchQueue(label: "bronze.camera.mux.\(index)")
            var ended = false
            group.enter()
            writerInput.requestMediaDataWhenReady(on: lane) {
                guard !ended else { return }
                while writerInput.isReadyForMoreMediaData {
                    if writer.status == .writing, let sample = readerOutput.copyNextSampleBuffer(), writerInput.append(sample) { continue }
                    ended = true
                    writerInput.markAsFinished()
                    group.leave()
                    return
                }
            }
        }
        group.notify(queue: .global(qos: .userInitiated)) {
            withExtendedLifetime(keep) {}
            guard reader.status == .completed, writer.status == .writing else {
                reader.cancelReading()
                writer.cancelWriting()
                done(false)
                return
            }
            writer.finishWriting { done(writer.status == .completed) }
        }
    }
}

/// Caixa arrastável por cima da câmera. O teclado arrasta pela alça (para não tocar nota ao mover);
/// o display arrasta por qualquer ponto.
private final class BronzeCameraFloat: UIView, UIGestureRecognizerDelegate {
    var moved: ((CGPoint) -> Void)?
    /// Multiplica o zoom atual (pinça ou rolagem).
    var zoomed: ((CGFloat) -> Void)?
    private var grabOffset: CGPoint = .zero

    func attachPan(to view: UIView) {
        let pan = UIPanGestureRecognizer(target: self, action: #selector(pan(_:)))
        pan.maximumNumberOfTouches = 1
        pan.delegate = self
        view.addGestureRecognizer(pan)
    }

    /// Pinça com dois dedos; no Mac (e trackpad no iPad), a rolagem em cima da área.
    func attachZoom(to view: UIView) {
        let pinch = UIPinchGestureRecognizer(target: self, action: #selector(pinch(_:)))
        pinch.delegate = self
        view.addGestureRecognizer(pinch)
        let scroll = UIPanGestureRecognizer(target: self, action: #selector(scroll(_:)))
        scroll.allowedScrollTypesMask = .all
        scroll.allowedTouchTypes = []
        view.addGestureRecognizer(scroll)
    }

    func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith other: UIGestureRecognizer) -> Bool {
        other.view === gestureRecognizer.view
    }

    @objc private func pan(_ gesture: UIPanGestureRecognizer) {
        guard let stage = superview else { return }
        let point = gesture.location(in: stage)
        switch gesture.state {
        case .began: grabOffset = CGPoint(x: center.x - point.x, y: center.y - point.y)
        case .changed, .ended:
            center = Self.clamped(CGPoint(x: point.x + grabOffset.x, y: point.y + grabOffset.y), size: bounds.size, in: stage.bounds)
            if gesture.state == .ended { moved?(center) }
        default: break
        }
    }

    @objc private func pinch(_ gesture: UIPinchGestureRecognizer) {
        guard gesture.state == .changed || gesture.state == .ended else { return }
        zoomed?(gesture.scale)
        gesture.scale = 1
    }

    @objc private func scroll(_ gesture: UIPanGestureRecognizer) {
        guard gesture.state == .changed || gesture.state == .ended else { return }
        let delta = gesture.translation(in: self).y
        gesture.setTranslation(.zero, in: self)
        zoomed?(exp(delta / 300))
    }

    static func clamped(_ center: CGPoint, size: CGSize, in area: CGRect) -> CGPoint {
        CGPoint(x: min(max(center.x, area.minX + size.width / 2), max(area.minX + size.width / 2, area.maxX - size.width / 2)),
                y: min(max(center.y, area.minY + size.height / 2), max(area.minY + size.height / 2, area.maxY - size.height / 2)))
    }
}

/// Câmera em tela cheia com o teclado e o display por cima.
final class BronzeCameraStageView: UIView {
    private let preview = BronzeCameraPreview()
    /// Teclado e display ficam aqui dentro. No celular a tela fica em pé; deitado, só esta área gira (±90°)
    /// e fica deitada para quem vê, como na câmera do iPhone. As barras não giram.
    private let overlay = UIView()
    private(set) var turn: CGFloat = 0
    #if !targetEnvironment(macCatalyst)
    private let motion = CMMotionManager()
    #endif
    private let keyboardBox = BronzeCameraFloat()
    private let handle = UIView()
    private let grip = UIView()
    private let keyboard = BronzePerformanceKeyboardView(frame: .zero)
    private let chordBox = BronzeCameraFloat()
    private let chordLabel = UILabel()
    private var subscriptions: Set<AnyCancellable> = []
    private var snapshotLink: CADisplayLink?
    private weak var camera: BronzeCameraController?
    var showKeyboard = true { didSet { keyboardBox.isHidden = !showKeyboard; if showKeyboard != oldValue { keyboard.releaseAllNotes() } } }
    var showChords = true { didSet { chordBox.isHidden = !showChords } }
    private var onMac: Bool { BronzePlayerLayout.runsOnMac }
    private var phone: Bool { !onMac && !BronzePlayerLayout.runsOnIPad }

    init(model: BronzeNativeAppModel, camera: BronzeCameraController) {
        self.camera = camera
        super.init(frame: .zero)
        backgroundColor = .black
        addSubview(preview)
        addSubview(overlay)
        camera.preview = preview

        keyboard.noteRange = phone ? BronzePerformanceKeyboardView.splitRange : BronzePerformanceKeyboardView.fullRange
        keyboard.onNote = { [weak model] note, pressed, velocity in model?.setKeyboardNote(note, pressed: pressed, velocity: velocity) }
        keyboardBox.backgroundColor = UIColor(white: 0.03, alpha: 0.72)
        keyboardBox.layer.cornerRadius = 10
        keyboardBox.layer.borderWidth = 1
        keyboardBox.layer.borderColor = UIColor(red: 0.75, green: 0.30, blue: 1, alpha: 0.55).cgColor
        grip.backgroundColor = UIColor(white: 1, alpha: 0.55)
        grip.layer.cornerRadius = 2.5
        handle.accessibilityLabel = "Arrastar o teclado"
        handle.isAccessibilityElement = true
        keyboardBox.addSubview(handle)
        handle.addSubview(grip)
        keyboardBox.addSubview(keyboard)
        keyboardBox.attachPan(to: handle)
        keyboardBox.attachZoom(to: handle)
        keyboardBox.zoomed = { [weak self] factor in
            let layout = BronzeCameraLayout.shared
            layout.keyboardScale = min(BronzeCameraLayout.keyboardScales.upperBound, max(BronzeCameraLayout.keyboardScales.lowerBound, layout.keyboardScale * factor))
            self?.setNeedsLayout()
        }
        keyboardBox.moved = { [weak self] center in
            guard let self, self.overlay.bounds.width > 0 else { return }
            let area = self.overlay.bounds
            BronzeCameraLayout.shared.setCenter(CGPoint(x: center.x / area.width, y: center.y / area.height),
                                                for: .keyboard, portrait: area.height > area.width)
        }
        overlay.addSubview(keyboardBox)

        chordBox.backgroundColor = UIColor(white: 0.03, alpha: 0.72)
        chordBox.layer.cornerRadius = 14
        chordBox.layer.borderWidth = 1
        chordBox.layer.borderColor = UIColor(red: 0.94, green: 0.68, blue: 0.40, alpha: 0.55).cgColor
        chordLabel.font = UIFont(name: "JetBrainsMono-ExtraBold", size: chordFontSize) ?? .boldSystemFont(ofSize: chordFontSize)
        chordLabel.textColor = UIColor(red: 0.94, green: 0.68, blue: 0.40, alpha: 1)
        chordLabel.textAlignment = .center
        chordLabel.adjustsFontSizeToFitWidth = true
        chordLabel.minimumScaleFactor = 0.5
        chordLabel.text = "–"
        chordBox.addSubview(chordLabel)
        chordBox.attachPan(to: chordBox)
        chordBox.attachZoom(to: chordBox)
        chordBox.zoomed = { [weak self] factor in
            let layout = BronzeCameraLayout.shared
            layout.chordScale = min(BronzeCameraLayout.chordScales.upperBound, max(BronzeCameraLayout.chordScales.lowerBound, layout.chordScale * factor))
            self?.setNeedsLayout()
        }
        chordBox.isAccessibilityElement = true
        chordBox.accessibilityLabel = "Display de acordes"
        chordBox.moved = { [weak self] center in
            guard let self, self.overlay.bounds.width > 0 else { return }
            let area = self.overlay.bounds
            BronzeCameraLayout.shared.setCenter(CGPoint(x: center.x / area.width, y: center.y / area.height),
                                                for: .chord, portrait: area.height > area.width)
        }
        overlay.addSubview(chordBox)

        model.midiKeyboardNotes.$value.receive(on: DispatchQueue.main)
            .sink { [weak self] notes in self?.keyboard.midiNotes = notes }.store(in: &subscriptions)
        model.chordDisplay.$value.receive(on: DispatchQueue.main)
            .sink { [weak self] chord in
                self?.chordLabel.text = chord.isEmpty ? "–" : chord
                self?.chordBox.accessibilityValue = chord
            }.store(in: &subscriptions)
        camera.$recording.receive(on: DispatchQueue.main)
            .sink { [weak self] recording in self?.setSnapshots(recording) }.store(in: &subscriptions)
    }

    required init?(coder: NSCoder) { fatalError("BronzeCameraStageView não usa storyboard") }

    deinit { snapshotLink?.invalidate() }

    func tearDown() {
        #if !targetEnvironment(macCatalyst)
        motion.stopAccelerometerUpdates()
        #endif
        snapshotLink?.invalidate(); snapshotLink = nil
        keyboard.releaseAllNotes()
        subscriptions.removeAll()
        preview.isPaused = true
    }

    private var chordSize: CGSize {
        let base = onMac ? CGSize(width: 260, height: 82) : (phone ? CGSize(width: 170, height: 54) : CGSize(width: 230, height: 74))
        let scale = BronzeCameraLayout.shared.chordScale
        return CGSize(width: base.width * scale, height: base.height * scale)
    }
    private var chordFontSize: CGFloat { (onMac ? 40 : (phone ? 26 : 36)) * BronzeCameraLayout.shared.chordScale }

    /// Teclas da mesma altura do teclado do player. No iPhone e no iPad vale a altura da paisagem, também na vertical.
    private var keyboardSize: CGSize {
        let scale = BronzeCameraLayout.shared.keyboardScale
        let full = max(200, usableArea.width - (phone ? 16 : 32))
        let playerHeight = onMac ? bounds.height : min(bounds.width, bounds.height)
        let keys = BronzePlayerLayout.keyboardHeight(compact: playerHeight < 500, height: playerHeight)
        // Zoom: menor que 1 encolhe tudo; maior que 1 só cresce a altura (a largura já é a da tela).
        return CGSize(width: max(140, min(full, full * scale)), height: keys * scale + 26)
    }

    /// Fim da barra de cima: o display começa logo abaixo dela.
    private var controlsBottom: CGFloat {
        safeAreaInsets.top + BronzeCameraStage.topBarMargin(phone: phone) + BronzeCameraStage.topBarHeight(onMac: onMac, phone: phone)
    }

    /// Começo da barra de baixo (a do REC): o teclado fica logo acima dela.
    private var bottomBarTop: CGFloat {
        bounds.maxY - safeAreaInsets.bottom - BronzeCameraStage.bottomBarHeight(onMac: onMac, phone: phone)
    }

    /// Parte da área do teclado e do display fora das barras (em pé: toda; deitado: entre as duas barras,
    /// que ficam nas pontas para quem vê).
    private var usableArea: CGRect {
        let area = overlay.bounds
        guard turn != 0 else { return area }
        let top = controlsBottom
        let bottom = bounds.maxY - bottomBarTop
        // Girado +90°: o começo (x = 0) é o alto do celular; girado -90°, é o pé.
        let start = turn > 0 ? top : bottom
        let end = turn > 0 ? bottom : top
        return CGRect(x: start, y: 0, width: max(0, area.width - start - end), height: area.height)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        preview.frame = bounds
        updateOrientation()
        let turned = turn != 0
        overlay.transform = .identity
        overlay.bounds = CGRect(origin: .zero, size: turned ? CGSize(width: bounds.height, height: bounds.width) : bounds.size)
        overlay.center = CGPoint(x: bounds.midX, y: bounds.midY)
        overlay.transform = CGAffineTransform(rotationAngle: turn)
        let area = overlay.bounds
        let usable = usableArea
        let keyboardSize = keyboardSize
        keyboardBox.bounds = CGRect(origin: .zero, size: keyboardSize)
        handle.frame = CGRect(x: 0, y: 0, width: keyboardSize.width, height: 20)
        grip.frame = CGRect(x: keyboardSize.width / 2 - 28, y: 7.5, width: 56, height: 5)
        keyboard.frame = CGRect(x: 6, y: 20, width: keyboardSize.width - 12, height: keyboardSize.height - 26)
        let layout = BronzeCameraLayout.shared
        let portrait = area.height > area.width
        let keyboardCenter = layout.center(.keyboard, portrait: portrait).map { CGPoint(x: $0.x * area.width, y: $0.y * area.height) }
            ?? CGPoint(x: usable.midX, y: turned ? area.maxY - keyboardSize.height / 2 - 8 : bottomBarTop - keyboardSize.height / 2 - 8)
        keyboardBox.center = BronzeCameraFloat.clamped(keyboardCenter, size: keyboardSize, in: area)
        chordBox.bounds = CGRect(origin: .zero, size: chordSize)
        if chordLabel.font.pointSize != chordFontSize { chordLabel.font = chordLabel.font.withSize(chordFontSize) }
        chordLabel.frame = chordBox.bounds.insetBy(dx: 12, dy: 6)
        let chordCenter = layout.center(.chord, portrait: portrait).map { CGPoint(x: $0.x * area.width, y: $0.y * area.height) }
            ?? CGPoint(x: usable.midX, y: (turned ? 10 : controlsBottom + 10) + chordSize.height / 2)
        chordBox.center = BronzeCameraFloat.clamped(chordCenter, size: chordSize, in: area)
    }

    #if !targetEnvironment(macCatalyst)
    /// Celular: o sensor diz se ele está em pé ou deitado (funciona com o bloqueio de rotação ligado).
    /// Gravando, a posição fica travada (o vídeo tem um formato só).
    private func startMotion() {
        guard phone, motion.isAccelerometerAvailable, !motion.isAccelerometerActive else { return }
        motion.accelerometerUpdateInterval = 0.1
        motion.startAccelerometerUpdates(to: .main) { [weak self] data, _ in
            guard let self, let gravity = data?.acceleration, self.camera?.recording != true else { return }
            let x = gravity.x, y = gravity.y
            var next = self.turn
            if abs(x) > 0.65 && abs(x) > abs(y) + 0.15 {
                // Alto do celular para a esquerda (x negativo): a área gira +90°.
                next = x < 0 ? .pi / 2 : -.pi / 2
            } else if y < -0.65 && abs(y) > abs(x) + 0.15 {
                next = 0
            }
            guard next != self.turn else { return }
            self.keyboard.releaseAllNotes()
            self.turn = next
            UIView.animate(withDuration: 0.25) {
                self.setNeedsLayout()
                self.layoutIfNeeded()
            }
        }
    }
    #endif

    private func updateOrientation() {
        #if !targetEnvironment(macCatalyst)
        guard let interface = window?.windowScene?.interfaceOrientation else { return }
        let orientation: AVCaptureVideoOrientation
        switch interface {
        case .portrait: orientation = .portrait
        case .portraitUpsideDown: orientation = .portraitUpsideDown
        case .landscapeLeft: orientation = .landscapeLeft
        default: orientation = .landscapeRight
        }
        camera?.setOrientation(orientation)
        #endif
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        #if !targetEnvironment(macCatalyst)
        if window != nil { startMotion() } else { motion.stopAccelerometerUpdates() }
        #endif
        setNeedsLayout()
    }

    /// Para a gravação: a área como a pessoa vê e quanto ela está girada na tela.
    var recordingCanvas: (size: CGSize, turn: CGFloat) { (overlay.bounds.size, turn) }

    // Gravando: o teclado e o display entram no vídeo como estão na tela (30 por segundo).
    private func setSnapshots(_ on: Bool) {
        snapshotLink?.invalidate(); snapshotLink = nil
        guard on else { camera?.setOverlays([]); return }
        captureOverlays()
        let link = CADisplayLink(target: self, selector: #selector(captureOverlays))
        link.preferredFramesPerSecond = 30
        link.add(to: .main, forMode: .common)
        snapshotLink = link
    }

    @objc private func captureOverlays() {
        guard bounds.width > 0, let camera else { return }
        let scale = camera.quality.longSide / max(bounds.width, bounds.height)
        var next: [(image: CIImage, frame: CGRect)] = []
        // Do teclado vai só o teclado (sem a alça e sem a caixa).
        for (view, visible) in [(keyboard as UIView, showKeyboard), (chordBox as UIView, showChords)] where visible {
            let format = UIGraphicsImageRendererFormat()
            format.scale = scale
            format.opaque = false
            let image = UIGraphicsImageRenderer(bounds: view.bounds, format: format).image { _ in
                view.drawHierarchy(in: view.bounds, afterScreenUpdates: false)
            }
            guard let cgImage = image.cgImage else { continue }
            next.append((CIImage(cgImage: cgImage), view.convert(view.bounds, to: overlay)))
        }
        camera.setOverlays(next)
    }
}

private struct BronzeCameraCanvas: UIViewRepresentable {
    let model: BronzeNativeAppModel
    let camera: BronzeCameraController
    let showKeyboard: Bool
    let showChords: Bool
    let stage: (BronzeCameraStageView) -> Void

    func makeUIView(context: Context) -> BronzeCameraStageView {
        let view = BronzeCameraStageView(model: model, camera: camera)
        DispatchQueue.main.async { stage(view) }
        return view
    }

    func updateUIView(_ view: BronzeCameraStageView, context: Context) {
        view.showKeyboard = showKeyboard
        view.showChords = showChords
    }

    static func dismantleUIView(_ view: BronzeCameraStageView, coordinator: ()) { view.tearDown() }
}

private struct BronzeCameraVideo: Identifiable { let url: URL; var id: String { url.path } }

/// Tela do CAM: câmera, teclado, display e os botões (os botões não entram no vídeo).
struct BronzeCameraStage: View {
    let model: BronzeNativeAppModel
    /// Fecha a câmera (BronzeCameraPresenter): volta para a paisagem e sai.
    var close: () -> Void = {}
    @StateObject private var camera = BronzeCameraController()
    @State private var showKeyboard = BronzeCameraLayout.shared.showKeyboard
    @State private var showChords = BronzeCameraLayout.shared.showChords
    @State private var confirmRecord = false
    @State private var video: BronzeCameraVideo?
    @State private var notice: String?
    @State private var stageView: BronzeCameraStageView?
    @State private var watch: Timer?
    private var onMac: Bool { BronzePlayerLayout.runsOnMac }
    private var phone: Bool { !onMac && !BronzePlayerLayout.runsOnIPad }

    /// Medidas das barras (a view da câmera usa para pôr o display e o teclado fora delas).
    static func topBarHeight(onMac: Bool, phone: Bool) -> CGFloat { (onMac ? 40 : (phone ? 44 : 38)) + 12 }
    static func topBarMargin(phone: Bool) -> CGFloat { phone ? 6 : 12 }
    static func shutterSize(onMac: Bool, phone: Bool) -> CGFloat { onMac ? 54 : (phone ? 62 : 52) }
    static func bottomBarHeight(onMac: Bool, phone: Bool) -> CGFloat { shutterSize(onMac: onMac, phone: phone) + 14 }

    var body: some View {
        stage.bronzePhoneKeyboard()
        .background(Color.black.ignoresSafeArea())
        .statusBarHidden(true)
        .onAppear {
            camera.prepareMicrophone = { model.setCameraMicrophone($0) }
            camera.start()
            // Com o CAM aberto, o REC mapeado no MIDI liga e desliga o vídeo, sem confirmação.
            model.cameraRecordToggle = { if camera.recording { stopRecording() } else { startRecording() } }
        }
        .onDisappear {
            if camera.recording { stopRecording() }
            model.cameraRecordToggle = nil
            watch?.invalidate(); watch = nil
            camera.stop()
            BronzeCameraRotation.locked = nil
            BronzeCameraRotation.open = false
        }
        .onReceive(camera.$microphoneDenied) { denied in
            guard denied else { return }
            camera.microphoneDenied = false
            notice = "Sem acesso ao microfone. Libere o Bronze Keys nos Ajustes do sistema."
        }
        .onChange(of: showKeyboard) { BronzeCameraLayout.shared.showKeyboard = $0 }
        .onChange(of: showChords) { BronzeCameraLayout.shared.showChords = $0 }
        .alert("Gravar vídeo?", isPresented: $confirmRecord) {
            Button("Cancelar", role: .cancel) {}
            Button("Gravar") { startRecording() }
        } message: {
            let names = BronzeRecordingSupport.sources.filter { model.recordSources & $0.bit != 0 }.map(\.name) + (camera.microphone ? ["Microfone"] : [])
            Text("Entra na gravação: \(names.joined(separator: ", ")). Qualidade \(camera.quality.rawValue). Para mudar o áudio, abra Config Rec nas configurações.")
        }
        .alert(notice ?? "", isPresented: Binding(get: { notice != nil }, set: { if !$0 { notice = nil } })) {
            Button("OK", role: .cancel) {}
        }
        .background(BronzeNativeDocumentExport(url: video?.url) { discard() })
    }

    private var stage: some View {
        ZStack {
            BronzeCameraCanvas(model: model, camera: camera, showKeyboard: showKeyboard, showChords: showChords) { stageView = $0 }
                .ignoresSafeArea()
            if camera.access == .denied || camera.access == .unavailable {
                Text(camera.access == .denied ? "Sem acesso à câmera. Libere o Bronze Keys nos Ajustes do sistema." : "Nenhuma câmera encontrada.")
                    .font(.bronzeUI(phone ? 12 : 15)).foregroundStyle(.white).multilineTextAlignment(.center)
                    .padding(16).frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            // Em cima: microfone, Keyboard, Acordes e qualidade. Embaixo: Voltar | REC no meio | filtro e câmera.
            VStack(spacing: 0) {
                topBar.padding(.top, Self.topBarMargin(phone: phone))
                Spacer(minLength: 0)
                bottomBar
            }
            if camera.finishing {
                ProgressView("Salvando vídeo…").tint(.white).foregroundStyle(.white).font(.bronzeUI(13))
                    .padding(16).background(.black.opacity(0.85)).clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
    }

    private var uiSize: CGFloat { onMac ? 14 : (phone ? 13 : 12) }
    private var barHeight: CGFloat { onMac ? 40 : (phone ? 44 : 38) }
    private var radius: CGFloat { onMac || phone ? 10 : 8 }
    /// Celular com o menu da entrada do microfone: os botões de cima estreitam para caber em pé.
    private var tight: Bool { phone && model.recordingAvailable && camera.microphone && camera.microphoneInputs.count > 1 }
    private var topSize: CGFloat { tight ? 11.5 : uiSize }
    private var busy: Bool { camera.recording || camera.finishing }

    private var topBar: some View {
        HStack(spacing: phone ? (tight ? 4 : 6) : 8) { micToggle; micInputMenu; keyboardToggle; chordsToggle; qualityMenu }
            .frame(height: barHeight)
            .padding(6)
            .background(RoundedRectangle(cornerRadius: radius + 6, style: .continuous).fill(Color.black.opacity(0.55)))
    }

    /// Barra de baixo, como um app de câmera: o REC redondo no meio.
    private var bottomBar: some View {
        let shutter = Self.shutterSize(onMac: onMac, phone: phone)
        let clockWidth: CGFloat = onMac ? 64 : 56
        return ZStack {
            HStack(spacing: phone ? 6 : 10) {
                closeButton
                Spacer(minLength: 0)
                filterMenu
                cameraMenu
            }
            if model.recordingAvailable {
                TimelineView(.animation(minimumInterval: 1.0 / 30.0, paused: !camera.recording)) { context in
                    HStack(spacing: 10) {
                        Text(camera.recordStart.map { Self.elapsed(context.date.timeIntervalSince($0)) } ?? "")
                            .font(.bronzeUI(uiSize + 1)).monospacedDigit().foregroundStyle(Color(bronzeHex: 0xff8f98))
                            .frame(width: clockWidth, alignment: .trailing)
                        shutterButton(size: shutter, phase: context.date.timeIntervalSinceReferenceDate * 2 * Double.pi / 0.7)
                        Color.clear.frame(width: clockWidth, height: 1)
                    }
                }
            }
        }
        .frame(height: Self.bottomBarHeight(onMac: onMac, phone: phone))
        .padding(.horizontal, phone ? 10 : 16)
        .background(Color.black.opacity(0.55).ignoresSafeArea(edges: [.bottom, .horizontal]))
    }

    /// REC: anel branco com o círculo vermelho; gravando, vira um quadrado que pulsa.
    private func shutterButton(size: CGFloat, phase: Double) -> some View {
        let recording = camera.recording
        let inner = recording ? size * 0.42 : size * 0.76
        return Button { recTap() } label: {
            ZStack {
                Circle().strokeBorder(Color.white.opacity(0.92), lineWidth: 3)
                RoundedRectangle(cornerRadius: recording ? size * 0.1 : inner / 2, style: .continuous)
                    .fill(Color(bronzeHex: 0xff3b4a))
                    .frame(width: inner, height: inner)
                    .opacity(recording ? 0.65 + 0.35 * cos(phase) : 1)
            }
            .frame(width: size, height: size)
            .contentShape(Circle())
            .animation(.easeInOut(duration: 0.15), value: recording)
        }
        .buttonStyle(.plain)
        .disabled(camera.finishing || camera.access != .granted || model.recording)
        .opacity(camera.finishing || camera.access != .granted || model.recording ? 0.45 : 1)
        .accessibilityLabel(recording ? "Parar gravação do vídeo" : "Gravar vídeo")
        .accessibilityIdentifier("bronze.camera.rec")
    }

    /// Microfone na gravação: liga e desliga (só aparece com o REC).
    @ViewBuilder private var micToggle: some View {
        if model.recordingAvailable {
            Button { camera.setMicrophone(!camera.microphone) } label: {
                Image(systemName: camera.microphone ? "mic.fill" : "mic.slash.fill").font(.system(size: uiSize + 3, weight: .semibold))
            }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0x3ee07a), active: camera.microphone, size: uiSize, radius: radius, idleTint: true))
            .frame(width: onMac ? 48 : (phone ? (tight ? 42 : 50) : 46))
            .disabled(busy)
            .accessibilityLabel(camera.microphone ? "Desligar o microfone" : "Ligar o microfone")
            .accessibilityIdentifier("bronze.camera.mic")
        }
    }

    /// Com uma placa de áudio ligada: escolhe se o microfone é o do aparelho ou a entrada da placa.
    @ViewBuilder private var micInputMenu: some View {
        if model.recordingAvailable, camera.microphone, camera.microphoneInputs.count > 1 {
            let current = camera.microphoneInputs.first { $0.id == camera.microphoneInputID }
            Menu {
                Picker("Entrada do microfone", selection: Binding(get: { camera.microphoneInputID ?? "" },
                                                                  set: { camera.selectMicrophoneInput($0) })) {
                    ForEach(camera.microphoneInputs, id: \.id) { input in Text(input.name).tag(input.id) }
                }.pickerStyle(.inline)
            } label: {
                chip(Image(systemName: "chevron.down"), text: current.map { $0.builtIn ? (onMac ? "Mac" : "Aparelho") : "Placa" } ?? "Entrada",
                     size: topSize, height: barHeight, radius: radius)
            }
            .menuIndicator(.hidden).disabled(busy)
            .accessibilityLabel("Entrada do microfone")
            .accessibilityIdentifier("bronze.camera.micInput")
        }
    }

    private var keyboardToggle: some View {
        Button("Keyboard") { showKeyboard.toggle() }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color(bronzeHex: 0xc04dff), active: showKeyboard, size: topSize, radius: radius, idleTint: true))
            .frame(width: onMac ? 104 : (phone ? (tight ? 78 : 98) : 96))
            .accessibilityLabel(showKeyboard ? "Ocultar teclado" : "Mostrar teclado")
    }

    private var chordsToggle: some View {
        Button("Acordes") { showChords.toggle() }
            .buttonStyle(BronzeGlassButtonStyle(tint: Color.bronzeLight, active: showChords, size: topSize, radius: radius, idleTint: true))
            .frame(width: onMac ? 96 : (phone ? (tight ? 72 : 90) : 88))
            .accessibilityLabel(showChords ? "Ocultar display de acordes" : "Mostrar display de acordes")
    }

    /// Câmera: todas as do aparelho (frontal, traseiras, externas).
    private var cameraMenu: some View {
        Menu {
            Picker("Câmera", selection: Binding(get: { camera.cameraIndex }, set: { camera.selectCamera($0) })) {
                ForEach(Array(camera.cameraNames.enumerated()), id: \.offset) { index, name in Text(name).tag(index) }
            }.pickerStyle(.inline)
        } label: {
            chip(Image(systemName: "camera.rotate"), text: nil, size: uiSize, height: barHeight, radius: radius)
        }
        .menuIndicator(.hidden).disabled(busy || camera.cameraNames.isEmpty)
        .accessibilityLabel("Câmera")
    }

    private var qualityMenu: some View {
        Menu {
            Picker("Qualidade", selection: Binding(get: { camera.quality }, set: { camera.selectQuality($0) })) {
                ForEach(camera.qualities, id: \.self) { quality in Text(quality.rawValue).tag(quality) }
            }.pickerStyle(.inline)
        } label: {
            chip(nil, text: camera.quality.rawValue, size: topSize, height: barHeight, radius: radius)
        }
        .menuIndicator(.hidden).disabled(busy || camera.qualities.isEmpty)
        .accessibilityLabel("Qualidade da gravação")
    }

    private var filterMenu: some View {
        Menu {
            Picker("Filtro", selection: Binding(get: { camera.filter.name }, set: { name in
                if let filter = BronzeCameraFilter.all.first(where: { $0.name == name }) { camera.selectFilter(filter) }
            })) {
                ForEach(BronzeCameraFilter.all, id: \.name) { filter in Text(filter.name).tag(filter.name) }
            }.pickerStyle(.inline)
        } label: {
            chip(Image(systemName: "camera.filters"), text: camera.filter.name == "Normal" ? nil : camera.filter.name,
                 size: uiSize, height: barHeight, radius: radius)
        }
        .menuIndicator(.hidden).disabled(camera.finishing)
        .accessibilityLabel("Filtro")
    }

    /// Voltar: fecha a câmera e volta para o player.
    private var closeButton: some View {
        Button { close() } label: {
            chip(Image(systemName: "chevron.left"), text: "Voltar", size: uiSize, height: barHeight, radius: radius)
        }
        .buttonStyle(.plain)
        .disabled(busy)
        .opacity(busy ? 0.45 : 1)
        .accessibilityLabel("Voltar")
        .accessibilityIdentifier("bronze.camera.back")
    }

    private func chip(_ icon: Image?, text: String?, size: CGFloat, height: CGFloat, radius: CGFloat) -> some View {
        HStack(spacing: 5) {
            icon?.font(.system(size: size + 3, weight: .semibold))
            if let text { Text(text).font(.bronzeUI(size)).lineLimit(1) }
        }
        .foregroundStyle(.white.opacity(0.9))
        .padding(.horizontal, 10)
        .frame(minWidth: onMac ? 52 : (phone ? 50 : 48))
        .frame(height: height)
        .background(RoundedRectangle(cornerRadius: radius, style: .continuous).fill(Color.white.opacity(0.08)))
        .overlay(RoundedRectangle(cornerRadius: radius, style: .continuous).stroke(Color.white.opacity(0.18), lineWidth: 1))
        .contentShape(Rectangle())
    }

    private static func elapsed(_ seconds: TimeInterval) -> String {
        let total = max(0, Int(seconds))
        return String(format: "%d:%02d", total / 60, total % 60)
    }

    private func recTap() {
        if camera.recording { stopRecording() } else { confirmRecord = true }
    }

    private func startRecording() {
        guard model.recordingAvailable, !model.recording, let stageView else { return }
        let canvas = stageView.recordingCanvas
        let started = camera.startRecording(stage: canvas.size, turn: canvas.turn) { model.startCameraAudio(at: $0) }
        guard started else {
            notice = "Não foi possível iniciar a gravação. Confira se o áudio está ativo."
            return
        }
        // O vídeo tem o formato da tela: gravando, a rotação fica travada na posição atual.
        BronzeCameraRotation.locked = Self.currentOrientationMask(stageView)
        // O motor pode reiniciar o áudio (troca de interface) e fechar a gravação sozinho.
        watch?.invalidate()
        watch = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { _ in
            Task { @MainActor in if camera.recording && !model.cameraAudioRunning { stopRecording() } }
        }
    }

    private static func currentOrientationMask(_ view: UIView) -> UIInterfaceOrientationMask? {
        #if targetEnvironment(macCatalyst)
        return nil
        #else
        switch view.window?.windowScene?.interfaceOrientation {
        case .portrait: return .portrait
        case .portraitUpsideDown: return .portraitUpsideDown
        case .landscapeLeft: return .landscapeLeft
        case .landscapeRight: return .landscapeRight
        default: return nil
        }
        #endif
    }

    private func stopRecording() {
        watch?.invalidate(); watch = nil
        BronzeCameraRotation.locked = nil
        camera.stopRecording(stopAudio: { model.stopCameraAudio() }) { url in
            guard let url else { notice = "A gravação falhou e não foi salva."; return }
            save(url)
        }
    }

    /// iPad e iPhone: vai para a galeria. Mac: escolhe onde salvar.
    private func save(_ url: URL) {
        #if targetEnvironment(macCatalyst)
        video = BronzeCameraVideo(url: url)
        #else
        PHPhotoLibrary.requestAuthorization(for: .addOnly) { status in
            guard status == .authorized || status == .limited else {
                DispatchQueue.main.async {
                    notice = "Sem acesso às Fotos. Libere o Bronze Keys nos Ajustes para salvar o vídeo."
                    try? FileManager.default.removeItem(at: url.deletingLastPathComponent())
                }
                return
            }
            PHPhotoLibrary.shared().performChanges({
                PHAssetChangeRequest.creationRequestForAssetFromVideo(atFileURL: url)
            }) { ok, _ in
                DispatchQueue.main.async {
                    notice = ok ? "Vídeo salvo na galeria." : "Não foi possível salvar o vídeo na galeria."
                    try? FileManager.default.removeItem(at: url.deletingLastPathComponent())
                }
            }
        }
        #endif
    }

    private func discard() {
        if let url = video?.url { try? FileManager.default.removeItem(at: url.deletingLastPathComponent()) }
        video = nil
    }
}

/// Câmera em tela cheia por cima do player, apresentada pelo UIKit: ela gira para a vertical sem refazer o player.
final class BronzeCameraHostController: UIHostingController<BronzeCameraStage> {
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { BronzeCameraRotation.mask }
    override var prefersStatusBarHidden: Bool { true }
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { [.bottom] }
}

@MainActor enum BronzeCameraPresenter {
    static func open(model: BronzeNativeAppModel) {
        guard let root = BronzeNativeHostingController.current else { return }
        var presenter: UIViewController = root
        while let presented = presenter.presentedViewController {
            if presented is BronzeCameraHostController { return }
            presenter = presented
        }
        guard !presenter.isBeingDismissed, !presenter.isBeingPresented else { return }
        BronzeCameraLayout.shared.reload()
        let controller = BronzeCameraHostController(rootView: BronzeCameraStage(model: model))
        controller.rootView = BronzeCameraStage(model: model) { [weak controller] in close(controller) }
        controller.modalPresentationStyle = .fullScreen
        controller.view.backgroundColor = .black
        BronzeCameraRotation.locked = nil
        BronzeCameraRotation.open = true
        presenter.present(controller, animated: true)
    }

    /// Na vertical, primeiro volta para a paisagem; depois fecha, para o player aparecer já deitado.
    private static func close(_ controller: UIViewController?) {
        guard let controller, !controller.isBeingDismissed else { return }
        #if targetEnvironment(macCatalyst)
        let portrait = false
        #else
        let portrait = controller.view.window?.windowScene?.interfaceOrientation.isPortrait == true
        #endif
        BronzeCameraRotation.locked = nil
        BronzeCameraRotation.open = false
        DispatchQueue.main.asyncAfter(deadline: .now() + (portrait ? 0.45 : 0)) {
            controller.presentingViewController?.dismiss(animated: true)
        }
    }
}
