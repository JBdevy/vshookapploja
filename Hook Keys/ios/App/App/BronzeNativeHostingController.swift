import SwiftUI
import UIKit

@MainActor
final class BronzePhoneLandscapeLayout: ObservableObject {
    /// One per app: full-screen editors read it to match the player's side margins.
    static let shared = BronzePhoneLandscapeLayout()
    @Published private(set) var cameraOnLeft: Bool?

    /// iPhone landscape margins of the player: the camera side keeps the hardware inset
    /// less 8 pt, the opposite side only clears the rounded corner (at most 24 pt).
    func margins(for safeArea: EdgeInsets, layoutDirection: LayoutDirection) -> EdgeInsets? {
        guard !BronzePlayerLayout.runsOnMac, UIDevice.current.userInterfaceIdiom == .phone,
              safeArea.leading > 0 || safeArea.trailing > 0 else { return nil }
        let cameraOnLeading = cameraOnLeft.map { $0 == (layoutDirection == .leftToRight) }
        // Com a janela reduzida, as margens continuam do mesmo tamanho na tela.
        let scale = BronzePlayerLayout.windowScale
        return EdgeInsets(top: 0,
                          leading: (cameraOnLeading == false ? min(safeArea.leading, 24) : max(1, safeArea.leading - 8)) / scale,
                          bottom: 0,
                          trailing: (cameraOnLeading == true ? min(safeArea.trailing, 24) : max(1, safeArea.trailing - 8)) / scale)
    }

    func update(from scene: UIWindowScene) {
        let orientation: UIInterfaceOrientation
        if #available(iOS 26.0, *) { orientation = scene.effectiveGeometry.interfaceOrientation }
        else { orientation = scene.interfaceOrientation }
        let cameraOnLeft: Bool?
        switch orientation {
        case .landscapeRight: cameraOnLeft = true
        case .landscapeLeft: cameraOnLeft = false
        default: cameraOnLeft = nil
        }
        if self.cameraOnLeft != cameraOnLeft { self.cameraOnLeft = cameraOnLeft }
    }
}

/// Gives a full-screen editor the same lateral space as the player on iPhone.
private struct BronzePhoneMargins: ViewModifier {
    @ObservedObject private var layout = BronzePhoneLandscapeLayout.shared
    @Environment(\.layoutDirection) private var layoutDirection

    func body(content: Content) -> some View {
        GeometryReader { viewport in
            // Um caminho só: trocar de ramo ao girar (o desbloqueio põe o iPhone na vertical)
            // recriava a janela por baixo e fechava o que estava aberto em cima dela.
            let margins = layout.margins(for: viewport.safeAreaInsets, layoutDirection: layoutDirection)
            content
                .padding(.leading, margins?.leading ?? 0)
                .padding(.trailing, margins?.trailing ?? 0)
                .ignoresSafeArea(.container, edges: margins == nil ? [] : .horizontal)
        }
        .background(BronzeScreenBackground())
    }
}

/// iPhone com a janela reduzida: o SwiftUI mede o teclado na escala da tela, não na da janela, e o teclado já
/// escondido continuava "ocupando" o pé das janelas até fechar o app. Aqui a altura vem do próprio sistema.
@MainActor private final class BronzePhoneKeyboard: ObservableObject {
    static let shared = BronzePhoneKeyboard()
    /// Altura coberta pelo teclado, em pontos da tela, já sem a margem de baixo do aparelho.
    @Published private(set) var covered: CGFloat = 0

    private init() {
        let center = NotificationCenter.default
        center.addObserver(self, selector: #selector(willShow), name: UIResponder.keyboardWillShowNotification, object: nil)
        center.addObserver(self, selector: #selector(willHide), name: UIResponder.keyboardWillHideNotification, object: nil)
    }

    @objc private func willShow(_ note: Notification) {
        guard let frame = note.userInfo?[UIResponder.keyboardFrameEndUserInfoKey] as? CGRect,
              let window = BronzeNativeHostingController.current?.viewIfLoaded?.window else { return }
        let bottom = window.safeAreaInsets.bottom * BronzePlayerLayout.windowScale
        set(max(0, window.screen.bounds.height - frame.minY - bottom))
    }

    @objc private func willHide() { set(0) }

    private func set(_ value: CGFloat) { if abs(covered - value) > 0.5 { covered = value } }
}

private struct BronzePhoneKeyboardSpace: ViewModifier {
    @ObservedObject private var keyboard = BronzePhoneKeyboard.shared

    func body(content: Content) -> some View {
        content
            .safeAreaInset(edge: .bottom, spacing: 0) {
                Color.clear.frame(height: keyboard.covered / BronzePlayerLayout.windowScale).allowsHitTesting(false)
            }
            .ignoresSafeArea(.keyboard)
    }
}

/// A tela do Mac reduzida deixa os botões pequenos para o dedo: esta tela é montada numa área menor e
/// ampliada até `most` vezes, sem ficar mais baixa do que `needed`. Só no iPhone deitado.
private struct BronzePhoneZoom: ViewModifier {
    let most: CGFloat
    let needed: CGFloat

    func body(content: Content) -> some View {
        GeometryReader { area in
            let zoom = BronzePlayerLayout.windowScale < 1 ? min(most, max(1, area.size.height / needed)) : 1
            content
                .frame(width: area.size.width / zoom, height: area.size.height / zoom)
                .scaleEffect(zoom, anchor: .topLeading)
                .frame(width: area.size.width, height: area.size.height, alignment: .topLeading)
        }
    }
}

extension View {
    @ViewBuilder func bronzePhoneZoom(_ most: CGFloat, needed: CGFloat) -> some View {
        if BronzePlayerLayout.scaledDesktop { modifier(BronzePhoneZoom(most: most, needed: needed)) } else { self }
    }
    func bronzePhoneMargins() -> some View { modifier(BronzePhoneMargins()).bronzePhoneKeyboard() }
    /// Toda janela aberta por cima do player passa por aqui (direto ou pelo `bronzePhoneMargins`).
    @ViewBuilder func bronzePhoneKeyboard() -> some View {
        if BronzePlayerLayout.scaledDesktop { modifier(BronzePhoneKeyboardSpace()) } else { self }
    }
}

extension BronzeHost {
    /// No Audio Unit a DAW é dona do ciclo de vida: a tela nunca está "em segundo plano".
    @MainActor static var inBackground: Bool {
        #if BRONZE_AUDIO_UNIT
        return false
        #else
        return UIApplication.shared.applicationState == .background
        #endif
    }
}

/// Celular: janelas com teclado (como desbloquear a biblioteca) pedem a tela na vertical enquanto estão abertas,
/// porque o teclado em paisagem cobre quase tudo. Ao fechar a última, volta para a paisagem.
@MainActor enum BronzePortraitRequest {
    static var count = 0 { didSet { BronzeNativeHostingController.current?.refreshOrientation() } }
    static var active: Bool { count > 0 && UIDevice.current.userInterfaceIdiom == .phone }
}

/// CAM aberto (iPhone e iPad): a tela gira também para a vertical. Gravando, fica travada na posição em que começou,
/// porque o vídeo tem o formato da tela. Ao fechar, volta para a paisagem.
@MainActor enum BronzeCameraRotation {
    static var open = false { didSet { if open != oldValue { BronzeNativeHostingController.current?.refreshOrientation() } } }
    static var locked: UIInterfaceOrientationMask? { didSet { if locked != oldValue { BronzeNativeHostingController.current?.refreshOrientation() } } }
    /// Celular: a câmera fica em pé (deitado, só o teclado e o display giram). iPad: gira inteira.
    static var mask: UIInterfaceOrientationMask {
        guard open else { return .landscape }
        if UIDevice.current.userInterfaceIdiom == .phone { return .portrait }
        return locked ?? .allButUpsideDown
    }
}

private struct BronzePortraitWhileShown: ViewModifier {
    func body(content: Content) -> some View {
        content
            .onAppear { BronzePortraitRequest.count += 1 }
            .onDisappear { BronzePortraitRequest.count = max(0, BronzePortraitRequest.count - 1) }
    }
}

extension View {
    /// No iPhone gira a tela para a vertical enquanto esta janela estiver aberta.
    func bronzePortraitWhileShown() -> some View { modifier(BronzePortraitWhileShown()) }
}

/// Shared native host for iPad/iPhone and macOS via Mac Catalyst.
final class BronzeNativeHostingController: UIHostingController<BronzeNativeRootView> {
    private let phoneLandscapeLayout: BronzePhoneLandscapeLayout
    @MainActor static weak var current: BronzeNativeHostingController?
    func refreshOrientation() { updateOrientation() }

    init() {
        let phoneLandscapeLayout = BronzePhoneLandscapeLayout.shared
        self.phoneLandscapeLayout = phoneLandscapeLayout
        super.init(rootView: BronzeNativeRootView(account: BronzeNativeAccount(), phoneLandscapeLayout: phoneLandscapeLayout))
        Self.current = self
    }

    @MainActor required dynamic init?(coder aDecoder: NSCoder) {
        fatalError("BronzeNativeHostingController não usa storyboard")
    }

    override var prefersStatusBarHidden: Bool { true }
    override var shouldAutorotate: Bool { true }
    // Performance keys extend to the bottom edge. Give their touch-down priority
    // over the home gesture so the high-velocity region sounds immediately.
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge {
        [.bottom]
    }
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask {
        BronzePortraitRequest.active ? .portrait : BronzeCameraRotation.mask
    }
    override var preferredInterfaceOrientationForPresentation: UIInterfaceOrientation {
        BronzePortraitRequest.active ? .portrait : .landscapeRight
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        updateOrientation()
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        updatePhoneLandscapeLayout()
    }

    override func viewWillTransition(to size: CGSize, with coordinator: UIViewControllerTransitionCoordinator) {
        super.viewWillTransition(to: size, with: coordinator)
        coordinator.animate(alongsideTransition: nil) { [weak self] _ in
            self?.updatePhoneLandscapeLayout()
            self?.view.window?.setNeedsLayout() // No iPhone, a janela reduzida mede a tela de novo.
        }
    }

    private func updatePhoneLandscapeLayout() {
        guard UIDevice.current.userInterfaceIdiom == .phone, let scene = view.window?.windowScene else { return }
        phoneLandscapeLayout.update(from: scene)
    }

    private func updateOrientation() {
        #if !targetEnvironment(macCatalyst)
        // Com a câmera em tela cheia por cima, a janela é a dela.
        var top: UIViewController = self
        while let presented = top.presentedViewController { top = presented }
        guard isViewLoaded, let window = view.window ?? top.viewIfLoaded?.window else { return }
        setNeedsUpdateOfScreenEdgesDeferringSystemGestures()
        if #available(iOS 16.0, *), let scene = window.windowScene {
            // A câmera é apresentada por cima: ela também relê as orientações.
            var controller: UIViewController? = self
            while let current = controller {
                current.setNeedsUpdateOfSupportedInterfaceOrientations()
                controller = current.presentedViewController
            }
            scene.requestGeometryUpdate(.iOS(interfaceOrientations: supportedInterfaceOrientations)) { error in
                NSLog("[BronzeOrientation] %@", error.localizedDescription)
            }
        } else if BronzeCameraRotation.open {
            UIViewController.attemptRotationToDeviceOrientation()
        } else {
            // iOS 15 and the legacy UIApplication window lifecycle.
            UIDevice.current.setValue(preferredInterfaceOrientationForPresentation.rawValue, forKey: "orientation")
            UIViewController.attemptRotationToDeviceOrientation()
        }
        #endif
    }
}
