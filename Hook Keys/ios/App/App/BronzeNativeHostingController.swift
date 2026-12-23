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
        return EdgeInsets(top: 0,
                          leading: cameraOnLeading == false ? min(safeArea.leading, 24) : max(1, safeArea.leading - 8),
                          bottom: 0,
                          trailing: cameraOnLeading == true ? min(safeArea.trailing, 24) : max(1, safeArea.trailing - 8))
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
            if let margins = layout.margins(for: viewport.safeAreaInsets, layoutDirection: layoutDirection) {
                content
                    .padding(.leading, margins.leading)
                    .padding(.trailing, margins.trailing)
                    .ignoresSafeArea(.container, edges: .horizontal)
            } else {
                content
            }
        }
        .background(BronzeScreenBackground())
    }
}

extension View {
    func bronzePhoneMargins() -> some View { modifier(BronzePhoneMargins()) }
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
        BronzePortraitRequest.active ? .portrait : .landscape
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
        coordinator.animate(alongsideTransition: nil) { [weak self] _ in self?.updatePhoneLandscapeLayout() }
    }

    private func updatePhoneLandscapeLayout() {
        guard UIDevice.current.userInterfaceIdiom == .phone, let scene = view.window?.windowScene else { return }
        phoneLandscapeLayout.update(from: scene)
    }

    private func updateOrientation() {
        #if !targetEnvironment(macCatalyst)
        guard isViewLoaded, let window = view.window else { return }
        setNeedsUpdateOfScreenEdgesDeferringSystemGestures()
        if #available(iOS 16.0, *), let scene = window.windowScene {
            setNeedsUpdateOfSupportedInterfaceOrientations()
            scene.requestGeometryUpdate(.iOS(interfaceOrientations: supportedInterfaceOrientations)) { error in
                NSLog("[BronzeOrientation] %@", error.localizedDescription)
            }
        } else {
            // iOS 15 and the legacy UIApplication window lifecycle.
            UIDevice.current.setValue(preferredInterfaceOrientationForPresentation.rawValue, forKey: "orientation")
            UIViewController.attemptRotationToDeviceOrientation()
        }
        #endif
    }
}
