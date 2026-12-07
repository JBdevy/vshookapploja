import SwiftUI
import UIKit

/// Shared native host for iPad/iPhone and macOS via Mac Catalyst.
final class BronzeNativeHostingController: UIHostingController<BronzeNativeRootView> {
    init() {
        super.init(rootView: BronzeNativeRootView(account: BronzeNativeAccount()))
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
        .landscape
    }
    override var preferredInterfaceOrientationForPresentation: UIInterfaceOrientation {
        .landscapeRight
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        updateOrientation()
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
