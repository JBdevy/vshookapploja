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
