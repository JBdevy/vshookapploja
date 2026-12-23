import CoreAudioKit
import SwiftUI
import UIKit

/// Ponto de entrada do Audio Unit: cria o instrumento e mostra a mesma tela do
/// app Bronze Keys, com os dados do App Group (biblioteca, presets, timbres).
public final class BronzeKeysAUViewController: AUViewController, AUAudioUnitFactory {
    private var audioUnit: BronzeKeysAudioUnit?
    private var model: BronzeNativeAppModel?
    private var account: BronzeNativeAccount?
    private var hosting: UIViewController?

    public func createAudioUnit(with componentDescription: AudioComponentDescription) throws -> AUAudioUnit {
        let unit = try BronzeKeysAudioUnit(componentDescription: componentDescription, options: [])
        // A DAW pode pedir o plugin fora da thread principal (Mac, fora do processo).
        if Thread.isMainThread {
            prepare(unit)
        } else {
            DispatchQueue.main.sync { self.prepare(unit) }
        }
        return unit
    }

    private func prepare(_ unit: BronzeKeysAudioUnit) {
        audioUnit = unit
        let account = BronzeNativeAccount()
        let model = BronzeNativeAppModel(account: account, engine: unit.engine)
        self.account = account
        self.model = model
        unit.onRenderFormatChanged = { [weak model] in model?.hostRenderFormatChanged() }
        // O motor toca com a janela fechada: começa junto com o plugin.
        model.start()
        Task { await account.loadCatalog() }
        if isViewLoaded { installInterface() }
    }

    public override func loadView() {
        let container = BronzeAUContainerView()
        container.blocked = { [weak self] in
            self?.presentedViewController != nil || self?.hosting?.presentedViewController != nil
        }
        view = container
    }

    public override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        preferredContentSize = CGSize(width: 1128, height: 673)
        installInterface()
    }

    public override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        model?.stopPerformanceNotes()
    }

    private func installInterface() {
        guard hosting == nil, let model, let account else { return }
        let root = BronzeNativeRootView(account: account, phoneLandscapeLayout: .shared, model: model)
        let controller = UIHostingController(rootView: root)
        controller.view.backgroundColor = .black
        addChild(controller)
        controller.view.frame = view.bounds
        controller.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(controller.view)
        controller.didMove(toParent: self)
        hosting = controller
    }
}

/// No app a BronzeAppWindow manda o clique direito dos faders para o MIDI Learn. No AU a janela é
/// da DAW, então a vista do plugin faz o mesmo: pega o clique direito antes do arrasto do SwiftUI.
final class BronzeAUContainerView: UIView {
    var blocked: () -> Bool = { false }
    private var pending: (() -> Void)?

    private func secondaryAction(at point: CGPoint) -> (() -> Void)? {
        let router = BronzeSecondaryClickRouter.shared
        return router.action(at: convert(point, to: nil)) ?? router.action(at: point)
    }

    override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
        if let event, event.type == .touches, event.buttonMask.contains(.secondary), !blocked(),
           self.point(inside: point, with: event), let action = secondaryAction(at: point) {
            pending = action
            return self
        }
        return super.hitTest(point, with: event)
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        let action = pending
        pending = nil
        action?()
    }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {}
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {}
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {}
}
