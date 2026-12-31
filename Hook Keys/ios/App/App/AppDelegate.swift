import UIKit
import SwiftUI
#if !targetEnvironment(macCatalyst)
import CoreMotion
#endif

@main
class AppDelegate: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        BronzeKeyboard.install()
        return true
    }

    func application(_ application: UIApplication, supportedInterfaceOrientationsFor window: UIWindow?) -> UIInterfaceOrientationMask {
        window?.rootViewController?.supportedInterfaceOrientations ?? .portrait
    }

    #if targetEnvironment(macCatalyst)
    /// ⌘Q pergunta antes de sair, como o fechar da janela no Windows.
    override func buildMenu(with builder: UIMenuBuilder) {
        super.buildMenu(with: builder)
        guard builder.system == .main else { return }
        builder.replaceChildren(ofMenu: .quit) { _ in
            [UIKeyCommand(title: "Encerrar Bronze Keys", action: #selector(confirmQuit(_:)), input: "q", modifierFlags: .command)]
        }
    }

    @objc func confirmQuit(_ sender: Any?) { BronzeMacCloseGuard.shared.ask() }
    #endif
}

final class BronzeSceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?
    #if targetEnvironment(macCatalyst)
    private var appliedLaunchSize = false
    #endif

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options connectionOptions: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene else { return }
        #if targetEnvironment(macCatalyst)
        let appWindow: UIWindow = BronzeAppWindow(windowScene: windowScene)
        #else
        let appWindow: UIWindow = BronzePlayerLayout.scaledDesktop ? BronzeScaledWindow(windowScene: windowScene) : UIWindow(windowScene: windowScene)
        #endif
        appWindow.rootViewController = BronzeNativeHostingController()
        #if targetEnvironment(macCatalyst)
        windowScene.sizeRestrictions?.minimumSize = CGSize(width: 1024, height: 680)
        windowScene.title = "Bronze Keys"
        windowScene.titlebar?.titleVisibility = .hidden
        #endif
        window = appWindow
        appWindow.makeKeyAndVisible()
        #if targetEnvironment(macCatalyst)
        BronzeMacCloseGuard.shared.attach()
        #endif
        #if DEBUG && targetEnvironment(macCatalyst)
        BronzeMacSmoke.start(window: appWindow)
        #endif
    }

    func sceneWillResignActive(_ scene: UIScene) {
        #if !targetEnvironment(macCatalyst)
        BronzeLandscapeSides.shared.stop()
        #endif
        NotificationCenter.default.post(name: .bronzeKeysReleaseTouches, object: nil)
    }

    func sceneDidEnterBackground(_ scene: UIScene) {
        NotificationCenter.default.post(name: .bronzeKeysReleaseTouches, object: nil)
        UIApplication.shared.isIdleTimerDisabled = false
    }

    func sceneDidBecomeActive(_ scene: UIScene) {
        UIApplication.shared.isIdleTimerDisabled = true
        #if targetEnvironment(macCatalyst)
        BronzeMacCloseGuard.shared.attach()
        #endif
        #if !targetEnvironment(macCatalyst)
        NotificationCenter.default.post(name: .bronzeKeysForeground, object: nil)
        (window as? BronzeScaledWindow)?.refit()
        BronzeLandscapeSides.shared.start()
        #endif
        #if targetEnvironment(macCatalyst)
        if #available(macCatalyst 16.0, *), !appliedLaunchSize, let windowScene = scene as? UIWindowScene {
            appliedLaunchSize = true
            var frame = windowScene.effectiveGeometry.systemFrame
            frame.size = CGSize(width: 1128, height: 673)
            let preferences = UIWindowScene.GeometryPreferences.Mac()
            preferences.systemFrame = frame
            windowScene.requestGeometryUpdate(preferences) { error in
                NSLog("Bronze Keys: não foi possível aplicar o tamanho inicial: %@", error.localizedDescription)
            }
        }
        #endif
    }

    func sceneDidDisconnect(_ scene: UIScene) {
        NotificationCenter.default.post(name: .bronzeKeysStopAllNotes, object: nil)
        UIApplication.shared.isIdleTimerDisabled = false
    }
}

#if targetEnvironment(macCatalyst)
/// No Mac, o botão vermelho da janela e o ⌘Q mostram "Fechar o Bronze Keys?" antes de sair,
/// igual ao Windows. O botão de fechar da NSWindow passa a chamar `closeClicked(_:)`.
@MainActor final class BronzeMacCloseGuard: NSObject {
    static let shared = BronzeMacCloseGuard()
    private weak var confirmation: UIViewController?

    private var application: NSObject? {
        (NSClassFromString("NSApplication") as? NSObject.Type)?.value(forKey: "sharedApplication") as? NSObject
    }

    func attach(attempt: Int = 0) {
        guard let windows = application?.value(forKey: "windows") as? [NSObject] else { return }
        var attached = false
        for window in windows where window.responds(to: NSSelectorFromString("standardWindowButton:")) {
            typealias ButtonGetter = @convention(c) (AnyObject, Selector, Int) -> AnyObject?
            let getter = NSSelectorFromString("standardWindowButton:")
            let button = unsafeBitCast(window.method(for: getter), to: ButtonGetter.self)(window, getter, 0)
            guard let button = button as? NSObject, button.responds(to: NSSelectorFromString("setAction:")) else { continue }
            typealias ActionSetter = @convention(c) (AnyObject, Selector, Selector?) -> Void
            let setter = NSSelectorFromString("setAction:")
            button.setValue(self, forKey: "target")
            unsafeBitCast(button.method(for: setter), to: ActionSetter.self)(button, setter, #selector(closeClicked(_:)))
            attached = true
        }
        // A NSWindow aparece logo depois da cena: tenta de novo por alguns instantes.
        if !attached && attempt < 20 {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { [weak self] in self?.attach(attempt: attempt + 1) }
        }
    }

    @objc func closeClicked(_ sender: Any?) { ask() }

    func ask() {
        guard confirmation == nil else { return }
        guard let root = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
            .flatMap(\.windows).first(where: \.isKeyWindow)?.rootViewController
            ?? UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene }).first?.windows.first?.rootViewController else {
            quit(); return
        }
        var top = root
        while let presented = top.presentedViewController, !presented.isBeingDismissed { top = presented }
        let controller = UIHostingController(rootView: BronzeCloseConfirmationView(
            cancel: { [weak self] in self?.confirmation?.dismiss(animated: false) },
            confirm: { [weak self] in self?.quit() }))
        controller.modalPresentationStyle = .overFullScreen
        controller.modalTransitionStyle = .crossDissolve
        controller.view.backgroundColor = .clear
        confirmation = controller
        top.present(controller, animated: true)
    }

    private func quit() {
        // Salva a sessão e corta as notas antes de encerrar.
        NotificationCenter.default.post(name: .bronzeKeysReleaseTouches, object: nil)
        NotificationCenter.default.post(name: .bronzeKeysStopAllNotes, object: nil)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { [weak self] in
            _ = self?.application?.perform(NSSelectorFromString("terminate:"), with: nil)
        }
    }
}

/// Mesmo diálogo do Windows (`installDesktopCloseConfirmation.ts`).
struct BronzeCloseConfirmationView: View {
    let cancel: () -> Void
    let confirm: () -> Void
    @State private var closing = false
    var body: some View {
        ZStack {
            Color(red: 2 / 255, green: 2 / 255, blue: 4 / 255).opacity(0.78).ignoresSafeArea()
            VStack(alignment: .leading, spacing: 20) {
                HStack(spacing: 11) {
                    Image("BronzeBrand").resizable().scaledToFit().frame(width: 44, height: 44)
                        .clipShape(RoundedRectangle(cornerRadius: 11))
                    VStack(alignment: .leading, spacing: 2) {
                        Text("BRONZE KEYS").font(.bronzeUI(14)).tracking(1.7).foregroundStyle(Color(bronzeHex: 0xff9a3d))
                        Text("PERFORMANCE INSTRUMENT").font(.bronzeUI(8)).tracking(1.4).foregroundStyle(Color(bronzeHex: 0xa99b92))
                    }
                }
                HStack(spacing: 15) {
                    Text("!").font(.bronzeUI(27)).foregroundStyle(Color(bronzeHex: 0x160701))
                        .frame(width: 54, height: 54)
                        .background(LinearGradient(colors: [Color(bronzeHex: 0xffb452), Color(bronzeHex: 0xf2550a)], startPoint: .topLeading, endPoint: .bottomTrailing))
                        .clipShape(RoundedRectangle(cornerRadius: 15))
                    VStack(alignment: .leading, spacing: 5) {
                        Text("CONFIRMAR SAÍDA").font(.bronzeUI(9)).tracking(1.4).foregroundStyle(Color(bronzeHex: 0xff8b2c))
                        Text("Fechar o Bronze Keys?").font(.bronzeUI(28)).foregroundStyle(.white)
                        Text("Sua performance será interrompida e todas as notas em reprodução serão encerradas.")
                            .font(.bronzeUI(13)).foregroundStyle(Color(bronzeHex: 0xc8bbb3)).fixedSize(horizontal: false, vertical: true)
                    }
                }
                HStack(spacing: 10) {
                    Button("Continuar no app", action: cancel).keyboardShortcut(.cancelAction)
                        .buttonStyle(BronzeCloseButtonStyle(confirm: false))
                    Button("Fechar Bronze Keys") { closing = true; confirm() }.keyboardShortcut(.defaultAction)
                        .buttonStyle(BronzeCloseButtonStyle(confirm: true)).disabled(closing)
                }
            }.padding(22).frame(width: 520)
                .background(LinearGradient(colors: [Color(bronzeHex: 0x20120d), Color(bronzeHex: 0x0b090c), Color(bronzeHex: 0x130709)], startPoint: .topLeading, endPoint: .bottomTrailing))
                .clipShape(RoundedRectangle(cornerRadius: 18))
                .overlay(RoundedRectangle(cornerRadius: 18).stroke(Color(bronzeHex: 0xd99a4e).opacity(0.78)))
                .shadow(color: .black.opacity(0.72), radius: 45, y: 28)
        }.preferredColorScheme(.dark)
    }
}

private struct BronzeCloseButtonStyle: ButtonStyle {
    let confirm: Bool
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.font(.bronzeUI(13))
            .foregroundStyle(confirm ? Color(bronzeHex: 0x170800) : .white)
            .frame(maxWidth: .infinity, minHeight: 48)
            .background(LinearGradient(colors: confirm ? [Color(bronzeHex: 0xff9d3e), Color(bronzeHex: 0xef5a0b)] : [Color(bronzeHex: 0x313b4d), Color(bronzeHex: 0x151b27)], startPoint: .topLeading, endPoint: .bottomTrailing))
            .clipShape(RoundedRectangle(cornerRadius: 10))
            .overlay(RoundedRectangle(cornerRadius: 10).stroke(confirm ? Color(bronzeHex: 0xd99a4e) : Color(bronzeHex: 0x596478)))
            .brightness(configuration.isPressed ? 0.1 : 0)
    }
}
#endif

/// A tela do Mac no iPhone: a janela inteira é montada no tamanho da janela do Mac e reduzida para
/// caber na tela, então os modais, avisos e toques acompanham.
final class BronzeScaledWindow: UIWindow {
    /// Menor área em que a tela do Mac cabe inteira.
    private static let designSize = CGSize(width: 1330, height: 760)

    private var geometry: NSKeyValueObservation?

    override init(windowScene: UIWindowScene) {
        super.init(windowScene: windowScene)
        fit()
        // O iPhone abre em pé e só depois deita: a medida é refeita sempre que a cena muda, não só no layout.
        if #available(iOS 16.0, *) {
            geometry = windowScene.observe(\.effectiveGeometry) { [weak self] _, _ in
                DispatchQueue.main.async { self?.refit() }
            }
        }
    }

    /// Mede de novo agora e mais algumas vezes, até o giro terminar.
    func refit() {
        for delay in [0, 0.1, 0.3, 0.6, 1.2] {
            DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in self?.fit() }
        }
    }

    required init?(coder: NSCoder) { nil }

    override func layoutSubviews() {
        fit()
        super.layoutSubviews()
    }

    private func fit() {
        guard let scene = windowScene, var area = Optional(scene.coordinateSpace.bounds), area.width > 0, area.height > 0 else { return }
        let orientation: UIInterfaceOrientation
        if #available(iOS 26.0, *) { orientation = scene.effectiveGeometry.interfaceOrientation }
        else { orientation = scene.interfaceOrientation }
        // A posição da tela pode mudar antes do tamanho: vale a posição.
        if orientation != .unknown, orientation.isLandscape != (area.width > area.height) {
            area = CGRect(x: 0, y: 0, width: area.height, height: area.width)
        }
        // Em pé (câmera e janelas com teclado no iPhone) as telas continuam no tamanho normal.
        let scale = area.width > area.height ? min(1, area.width / Self.designSize.width, area.height / Self.designSize.height) : 1
        BronzePlayerLayout.windowScale = scale
        let size = CGSize(width: area.width / scale, height: area.height / scale)
        if abs(transform.a - scale) > 0.0001 { transform = CGAffineTransform(scaleX: scale, y: scale) }
        if abs(bounds.width - size.width) > 0.5 || abs(bounds.height - size.height) > 0.5 { bounds = CGRect(origin: .zero, size: size) }
        let middle = CGPoint(x: area.midX, y: area.midY)
        if abs(center.x - middle.x) > 0.5 || abs(center.y - middle.y) > 0.5 { center = middle }
    }
}

#if !targetEnvironment(macCatalyst)
/// Deitado, a tela vira para os dois lados mesmo com a rotação do aparelho bloqueada (pedido).
@MainActor final class BronzeLandscapeSides {
    static let shared = BronzeLandscapeSides()
    private let motion = CMMotionManager()
    private var candidate: UIInterfaceOrientation = .unknown
    private var count = 0

    func start() {
        guard motion.isAccelerometerAvailable, !motion.isAccelerometerActive else { return }
        motion.accelerometerUpdateInterval = 0.2
        motion.startAccelerometerUpdates(to: .main) { [weak self] data, _ in
            guard let force = data?.acceleration else { return }
            MainActor.assumeIsolated { self?.update(x: force.x, y: force.y) }
        }
    }

    func stop() { motion.stopAccelerometerUpdates(); count = 0 }

    private func update(x: Double, y: Double) {
        guard abs(x) > 0.5, abs(x) > abs(y), !BronzePortraitRequest.active, !BronzeCameraRotation.open else { count = 0; return }
        let side: UIInterfaceOrientation = x < 0 ? .landscapeRight : .landscapeLeft
        count = side == candidate ? count + 1 : 1
        candidate = side
        // Meio segundo no mesmo lado; depois, uma nova tentativa por segundo.
        guard count >= 3, (count - 3) % 5 == 0,
              #available(iOS 16.0, *), let scene = BronzeNativeHostingController.current?.viewIfLoaded?.window?.windowScene else { return }
        let current: UIInterfaceOrientation
        if #available(iOS 26.0, *) { current = scene.effectiveGeometry.interfaceOrientation }
        else { current = scene.interfaceOrientation }
        guard current.isLandscape, current != side else { return }
        scene.requestGeometryUpdate(.iOS(interfaceOrientations: side == .landscapeRight ? .landscapeRight : .landscapeLeft)) { _ in }
    }
}
#endif
