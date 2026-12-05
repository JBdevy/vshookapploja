#if os(iOS)
import SwiftUI
import UIKit

/// Editable envelope lanes handle their own taps, drags and context menus.
protocol IpadTimelineGestureSurface: AnyObject {}

private let timelineSelectionHoldDuration: TimeInterval = 0.45

/// The grid listens at the UIWindow. Exclude only the visible footprint of a
/// panel so a gesture starting over it cannot also seek or pan the timeline.
struct IpadFloatingPanelInput: UIViewRepresentable {
    func makeUIView(context: Context) -> Surface {
        let view = Surface()
        view.isUserInteractionEnabled = false
        return view
    }
    func updateUIView(_ uiView: Surface, context: Context) {}

    static func contains(_ touch: UITouch) -> Bool {
        guard let window = touch.window else { return false }
        return contains(touch.location(in: window), in: window)
    }

    static func contains(_ point: CGPoint, in window: UIWindow?) -> Bool {
        guard let window else { return false }
        return Surface.visiblePanels.allObjects.contains { panel in
            guard panel.window === window, panel.bounds.contains(panel.convert(point, from: window)) else { return false }
            var ancestor: UIView? = panel
            while let view = ancestor {
                if view.isHidden || view.alpha <= 0.01 { return false }
                if view.clipsToBounds && !view.bounds.contains(view.convert(point, from: window)) { return false }
                ancestor = view.superview
            }
            return true
        }
    }

    final class Surface: UIView {
        static let visiblePanels = NSHashTable<Surface>.weakObjects()
        override func didMoveToWindow() {
            super.didMoveToWindow()
            if window != nil { Self.visiblePanels.add(self) }
            else { Self.visiblePanels.remove(self) }
        }
    }
}

@MainActor enum IpadTimelinePointerContextMenu {
    static var contains: (UITouch) -> Bool = { _ in false }
}
struct IpadTimelinePointerEvent {
    enum Phase { case began, moved, ended, cancelled }
    enum Source { case pointer, touchDrag, touchMarquee }
    let phase: Phase
    let position: CGPoint
    let origin: CGPoint
    let secondary: Bool
    let modifiers: HardwareKeyboardModifiers
    var source = Source.pointer
    var windowPosition: CGPoint? = nil
    var direct: Bool { source != .pointer }
    var distance: CGFloat { hypot(position.x - origin.x, position.y - origin.y) }
}

struct IpadTimelineWheelEvent {
    enum Action: Equatable { case pan, zoom, verticalScroll, trackHeight, selectedHeight }
    let phase: IpadTimelinePointerEvent.Phase
    let delta: CGPoint
    let modifiers: HardwareKeyboardModifiers
    let precise: Bool
    let timestamp: TimeInterval
    var heldPrimaryButton = false

    func action(horizontal: Bool) -> Action {
        if modifiers.contains(.option) { return .verticalScroll }
        if modifiers == .shift { return .selectedHeight }
        if !modifiers.intersection([.command, .control]).isEmpty { return .trackHeight }
        return heldPrimaryButton || horizontal ? .pan : .zoom
    }
}

/// Direct item drags and empty-grid long presses are enabled separately.
struct IpadTimelinePointerProbe: UIViewRepresentable {
    var enabled: Bool
    var capturesPointer = true
    var acceptsTouch: ((CGPoint) -> Bool)? = nil
    var itemAtHoldPoint: ((CGPoint) -> UUID?)? = nil
    var openHeldItem: ((UUID, CGPoint, UIWindow) -> Void)? = nil
    var acceptsMarqueeTouch: ((CGPoint) -> Bool)? = nil
    var reset: UUID
    var accepts: (CGPoint) -> Bool
    var wantsAutoScroll: (CGPoint) -> Bool
    var event: (IpadTimelinePointerEvent) -> Void
    var wheel: (IpadTimelineWheelEvent) -> Void
    func makeUIView(context: Context) -> IpadTimelinePointerView { IpadTimelinePointerView() }
    func updateUIView(_ view: IpadTimelinePointerView, context: Context) {
        view.accepts = accepts; view.acceptsTouch = acceptsTouch; view.wantsAutoScroll = wantsAutoScroll
        view.event = event; view.wheel = wheel
        view.itemAtHoldPoint = itemAtHoldPoint; view.openHeldItem = openHeldItem
        view.acceptsMarqueeTouch = acceptsMarqueeTouch
        view.setEnabled(enabled, reset: reset, capturesPointer: capturesPointer)
    }
    static func dismantleUIView(_ view: IpadTimelinePointerView, coordinator: ()) { view.detach() }
}

final class IpadTimelinePointerView: UIView, UIGestureRecognizerDelegate {
    var accepts: (CGPoint) -> Bool = { _ in false }
    var acceptsTouch: ((CGPoint) -> Bool)?
    var itemAtHoldPoint: ((CGPoint) -> UUID?)? = nil
    var openHeldItem: ((UUID, CGPoint, UIWindow) -> Void)? = nil
    var acceptsMarqueeTouch: ((CGPoint) -> Bool)?
    var wantsAutoScroll: (CGPoint) -> Bool = { _ in false }
    var event: (IpadTimelinePointerEvent) -> Void = { _ in }
    var wheel: (IpadTimelineWheelEvent) -> Void = { _ in }
    private var active = false
    private var capturesPointer = true
    private var resetID: UUID?
    private weak var owner: UIWindow?
    private weak var wheelScrollView: UIScrollView?
    private var originalScrollTypes: UIScrollTypeMask?
    private var dragClock: CADisplayLink?
    private var touchOrigin = CGPoint.zero
    private var marqueeOrigin = CGPoint.zero
    private var heldItem: UUID?
    private var holdingMarquee = false
    private var wheelInterruptedClick = false
    private final class TickTarget: NSObject {
        weak var view: IpadTimelinePointerView?
        init(_ view: IpadTimelinePointerView) { self.view = view }
        @objc func tick() { view?.dragTick() }
    }
    private lazy var pointer = IpadGridPointerRecognizer(target: self, action: #selector(pointerChanged(_:)))
    private lazy var touchDrag = UIPanGestureRecognizer(target: self, action: #selector(touchChanged(_:)))
    private lazy var itemHold = UILongPressGestureRecognizer(target: self, action: #selector(openItemMenu(_:)))
    private lazy var marquee = UILongPressGestureRecognizer(target: self, action: #selector(marqueeChanged(_:)))
    private lazy var scroll = UIPanGestureRecognizer(target: self, action: #selector(wheelChanged(_:)))
    private lazy var mouseWheel = UIPanGestureRecognizer(target: self, action: #selector(wheelChanged(_:)))
    override init(frame: CGRect) { super.init(frame: frame); isUserInteractionEnabled = false }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func didMoveToWindow() {
        super.didMoveToWindow(); detach()
        guard let window else { return }
        owner = window
        pointer.delegate = self
        pointer.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.indirectPointer.rawValue)]
        pointer.cancelsTouchesInView = true
        touchDrag.delegate = self
        touchDrag.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.direct.rawValue)]
        touchDrag.maximumNumberOfTouches = 1
        touchDrag.cancelsTouchesInView = true
        touchDrag.isEnabled = active && acceptsTouch != nil
        itemHold.delegate = self
        itemHold.minimumPressDuration = 2.5
        itemHold.allowableMovement = 10
        itemHold.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.direct.rawValue), NSNumber(value: UITouch.TouchType.pencil.rawValue)]
        itemHold.delaysTouchesBegan = false
        itemHold.delaysTouchesEnded = false
        itemHold.isEnabled = active && itemAtHoldPoint != nil
        window.addGestureRecognizer(itemHold)
        marquee.delegate = self
        marquee.allowedTouchTypes = touchDrag.allowedTouchTypes
        marquee.minimumPressDuration = timelineSelectionHoldDuration
        marquee.allowableMovement = 8
        marquee.cancelsTouchesInView = true
        marquee.isEnabled = active && acceptsMarqueeTouch != nil
        for (gesture, mask) in [(scroll, UIScrollTypeMask.continuous), (mouseWheel, .discrete)] {
            gesture.delegate = self; gesture.allowedTouchTypes = []
            gesture.allowedScrollTypesMask = mask
            gesture.cancelsTouchesInView = false
            window.addGestureRecognizer(gesture)
        }
        window.addGestureRecognizer(pointer); window.addGestureRecognizer(touchDrag)
        window.addGestureRecognizer(marquee)
        updateWheelRouting()
    }
    override func didMoveToSuperview() { super.didMoveToSuperview(); updateWheelRouting() }
    override func layoutSubviews() { super.layoutSubviews(); updateWheelRouting() }
    /// The grid owns wheel zoom. Its UIScrollView still owns finger scrolling;
    /// only indirect scroll events are removed from that native pan recognizer.
    private func updateWheelRouting() {
        var parent = superview
        var candidate: UIScrollView?
        while let view = parent {
            if let scroll = view as? UIScrollView { candidate = scroll; break }
            parent = view.superview
        }
        if !active || window == nil { candidate = nil }
        if wheelScrollView !== candidate {
            restoreWheelRouting()
            wheelScrollView = candidate
            originalScrollTypes = candidate?.panGestureRecognizer.allowedScrollTypesMask
        }
        candidate?.panGestureRecognizer.allowedScrollTypesMask = []
    }
    private func restoreWheelRouting() {
        if let wheelScrollView, let originalScrollTypes {
            wheelScrollView.panGestureRecognizer.allowedScrollTypesMask = originalScrollTypes
        }
        wheelScrollView = nil; originalScrollTypes = nil
    }
    private func containsVisiblePoint(_ point: CGPoint) -> Bool {
        guard bounds.contains(point) else { return false }
        var ancestor = superview
        while let view = ancestor {
            if view.isHidden || view.alpha <= 0.01 { return false }
            if view.clipsToBounds && !view.bounds.contains(convert(point, to: view)) { return false }
            ancestor = view.superview
        }
        return true
    }
    func setEnabled(_ enabled: Bool, reset: UUID, capturesPointer: Bool = true) {
        if resetID != reset || active != enabled || self.capturesPointer != capturesPointer {
            pointer.isEnabled = false; scroll.isEnabled = false; mouseWheel.isEnabled = false
            touchDrag.isEnabled = false; marquee.isEnabled = false; itemHold.isEnabled = false
            resetID = reset; active = enabled; self.capturesPointer = capturesPointer
            pointer.isEnabled = enabled && capturesPointer; scroll.isEnabled = enabled; mouseWheel.isEnabled = enabled
        }
        touchDrag.isEnabled = enabled && acceptsTouch != nil
        itemHold.isEnabled = enabled && itemAtHoldPoint != nil
        marquee.isEnabled = enabled && acceptsMarqueeTouch != nil
        updateWheelRouting()
    }
    func detach() {
        dragClock?.invalidate(); dragClock = nil
        restoreWheelRouting()
        owner?.removeGestureRecognizer(itemHold); heldItem = nil
        owner?.removeGestureRecognizer(pointer); owner?.removeGestureRecognizer(touchDrag)
        owner?.removeGestureRecognizer(marquee); owner?.removeGestureRecognizer(scroll)
        owner?.removeGestureRecognizer(mouseWheel); owner = nil
        holdingMarquee = false
    }
    deinit { dragClock?.invalidate() }
    func gestureRecognizer(_ recognizer: UIGestureRecognizer, shouldReceive event: UIEvent) -> Bool {
        IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active)
    }
    func gestureRecognizer(_ recognizer: UIGestureRecognizer, shouldReceive touch: UITouch) -> Bool {
        let point = touch.location(in: self)
        guard IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active), containsVisiblePoint(point),
              !IpadFloatingPanelInput.contains(touch) else { return false }
        if recognizer === itemHold {
            guard let id = itemAtHoldPoint?(point), !ProgramChangeHeadAnchorView.contains(touch) else { return false }
            heldItem = id
        } else if recognizer === touchDrag {
            guard touch.type == .direct, acceptsTouch?(point) == true, !ProgramChangeHeadAnchorView.contains(touch) else { return false }
        } else if recognizer === marquee {
            guard touch.type == .direct, acceptsMarqueeTouch?(point) == true,
                  !ProgramChangeHeadAnchorView.contains(touch), !IpadTimelinePointerContextMenu.contains(touch) else { return false }
        } else {
            guard touch.type == .indirectPointer, accepts(point) else { return false }
        }
        var view = touch.view
        while let candidate = view, candidate !== window {
            if (recognizer !== itemHold && candidate is IpadTimelineGestureSurface) || candidate is UITextView || (recognizer !== pointer && candidate is UIControl) { return false }
            view = candidate.superview
        }
        if recognizer === touchDrag { touchOrigin = point }
        if recognizer === marquee { marqueeOrigin = point }
        return true
    }
    override func gestureRecognizerShouldBegin(_ recognizer: UIGestureRecognizer) -> Bool {
        if recognizer === touchDrag { return active && acceptsTouch != nil }
        if recognizer === marquee {
            return IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active)
                && containsVisiblePoint(marqueeOrigin) && acceptsMarqueeTouch?(marqueeOrigin) == true
        }
        let point = recognizer === pointer ? convert(pointer.position, from: owner) : recognizer.location(in: self)
        guard IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active),
              containsVisiblePoint(point), accepts(point) else { return false }
        if recognizer !== pointer, IpadFloatingPanelInput.contains(recognizer.location(in: window), in: window) { return false }
        var target = owner?.hitTest(convert(point, to: owner), with: nil)
        while let candidate = target, candidate !== owner {
            if candidate is UITextView || (recognizer === pointer && !pointer.secondary && candidate is UIControl) { return false }
            target = candidate.superview
        }
        return true
    }
    func gestureRecognizer(_ recognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith other: UIGestureRecognizer) -> Bool {
        (recognizer === pointer && other === mouseWheel) || (recognizer === mouseWheel && other === pointer)
    }

    @objc private func touchChanged(_ gesture: UIPanGestureRecognizer) {
        let point = gesture.location(in: self)
        let phase: IpadTimelinePointerEvent.Phase
        switch gesture.state {
        case .began:
            event(.init(phase: .began, position: touchOrigin, origin: touchOrigin,
                        secondary: false, modifiers: [], source: .touchDrag))
            phase = .moved
        case .changed: phase = .moved
        case .ended: phase = .ended
        case .cancelled, .failed: phase = .cancelled
        default: return
        }
        event(.init(phase: phase, position: point, origin: touchOrigin,
                    secondary: false, modifiers: [], source: .touchDrag))
    }
    @objc private func openItemMenu(_ gesture: UILongPressGestureRecognizer) {
        guard gesture.state == .began, let id = heldItem, let window,
              itemAtHoldPoint?(gesture.location(in: self)) == id else { return }
        openHeldItem?(id, gesture.location(in: window), window)
    }
    @objc private func marqueeChanged(_ gesture: UILongPressGestureRecognizer) {
        let phase: IpadTimelinePointerEvent.Phase
        let point: CGPoint
        switch gesture.state {
        case .began:
            holdingMarquee = true
            phase = .began; point = marqueeOrigin
        case .changed where holdingMarquee:
            phase = .moved; point = gesture.location(in: self)
        case .ended where holdingMarquee:
            holdingMarquee = false
            phase = .ended; point = gesture.location(in: self)
        case .cancelled where holdingMarquee:
            holdingMarquee = false
            phase = .cancelled; point = marqueeOrigin
        default: return
        }
        event(.init(phase: phase, position: point, origin: marqueeOrigin,
                    secondary: false, modifiers: [], source: .touchMarquee))
    }
    @objc private func pointerChanged(_ recognizer: IpadGridPointerRecognizer) {
        let phase: IpadTimelinePointerEvent.Phase
        switch recognizer.state {
        case .began:
            phase = .began
            wheelInterruptedClick = false
            dragClock?.invalidate()
            let clock = CADisplayLink(target: TickTarget(self), selector: #selector(TickTarget.tick))
            clock.preferredFramesPerSecond = 30; clock.add(to: .main, forMode: .common); dragClock = clock
        case .changed: phase = .moved
        case .ended: phase = .ended; dragClock?.invalidate(); dragClock = nil
        case .cancelled, .failed: phase = .cancelled; dragClock?.invalidate(); dragClock = nil
        default: return
        }
        guard !wheelInterruptedClick else { return }
        event(.init(phase: phase, position: convert(recognizer.position, from: owner),
                    origin: convert(recognizer.origin, from: owner), secondary: recognizer.secondary,
                    modifiers: recognizer.modifiers, windowPosition: recognizer.position))
    }
    private func dragTick() {
        guard pointer.state == .changed, !wheelInterruptedClick else { return }
        if !IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active) {
            pointer.isEnabled = false; pointer.isEnabled = active; return
        }
        let point = convert(pointer.position, from: owner)
        guard wantsAutoScroll(point) else { return }
        event(.init(phase: .moved, position: point, origin: convert(pointer.origin, from: owner),
                    secondary: pointer.secondary, modifiers: pointer.modifiers))
    }
    @objc private func wheelChanged(_ recognizer: UIPanGestureRecognizer) {
        guard IpadHardwareKeyboardFocus.permitsInput(in: self, enabled: active) else { return }
        let phase: IpadTimelinePointerEvent.Phase
        switch recognizer.state {
        case .began: phase = .began
        case .changed: phase = .moved
        case .ended: phase = .ended
        case .cancelled: phase = .cancelled
        default: return
        }
        let delta = recognizer.translation(in: self); recognizer.setTranslation(.zero, in: self)
        let point = recognizer.location(in: self)
        guard containsVisiblePoint(point), accepts(point),
              !IpadFloatingPanelInput.contains(recognizer.location(in: window), in: window) else { return }
        let modifiers = HardwareKeyboardModifiers(rawValue: UInt(bitPattern: recognizer.modifierFlags.rawValue))
        let precise = recognizer !== mouseWheel
        let held = !precise && modifiers.isEmpty && !pointer.secondary && [.began, .changed].contains(pointer.state)
        if held && delta != .zero && !wheelInterruptedClick {
            wheelInterruptedClick = true
            event(.init(phase: .cancelled, position: point, origin: convert(pointer.origin, from: owner),
                        secondary: false, modifiers: modifiers))
        }
        if delta != .zero || phase != .moved {
            wheel(.init(phase: phase, delta: delta, modifiers: modifiers, precise: precise,
                        timestamp: ProcessInfo.processInfo.systemUptime, heldPrimaryButton: held))
        }
    }
}

final class IpadGridPointerRecognizer: UIGestureRecognizer {
    private(set) var origin = CGPoint.zero
    private(set) var position = CGPoint.zero
    private(set) var secondary = false
    private(set) var modifiers: HardwareKeyboardModifiers = []
    private func update(_ event: UIEvent) {
        var value: HardwareKeyboardModifiers = []
        if event.modifierFlags.contains(.shift) { value.insert(.shift) }
        if event.modifierFlags.contains(.command) { value.insert(.command) }
        if event.modifierFlags.contains(.control) { value.insert(.control) }
        if event.modifierFlags.contains(.alternate) { value.insert(.option) }
        modifiers = value
    }
    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) {
        guard touches.count == 1, let touch = touches.first, touch.type == .indirectPointer else { state = .failed; return }
        if ProgramChangeHeadAnchorView.contains(touch) { state = .failed; return }
        secondary = event.buttonMask.contains(.secondary)
        if !secondary {
            var target = touch.view
            while let candidate = target, candidate !== view {
                if candidate is UIControl { state = .failed; return }
                target = candidate.superview
            }
        }
        // The grid distinguishes a secondary click from a range drag on release.
        origin = touch.location(in: view); position = origin; update(event)
        state = .began
    }
    override func canBePrevented(by preventingGestureRecognizer: UIGestureRecognizer) -> Bool {
        !secondary && super.canBePrevented(by: preventingGestureRecognizer)
    }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent) {
        if let touch = touches.first { position = touch.location(in: view) }
        update(event); state = .changed
    }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent) {
        if let touch = touches.first { position = touch.location(in: view) }
        update(event); state = .ended
    }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) { state = .cancelled }
}
// Direct touch is separate from the mouse recognizer: a zero-distance
// SwiftUI drag otherwise competes with secondary-button ruler selection.
struct IpadRulerTouchInput: UIViewRepresentable {
    var enabled: Bool
    var drag: (CGFloat, CGFloat, Bool, Bool) -> Void
    var selection: ((CGFloat, CGFloat, Bool, Bool) -> Void)?
    var tap: (CGFloat) -> Void
    func makeUIView(context: Context) -> IpadRulerTouchView { IpadRulerTouchView() }
    func updateUIView(_ view: IpadRulerTouchView, context: Context) {
        view.isUserInteractionEnabled = enabled; view.drag = drag; view.selection = selection; view.tap = tap
    }
}
final class IpadRulerTouchView: UIView {
    var drag: ((CGFloat, CGFloat, Bool, Bool) -> Void)?
    var selection: ((CGFloat, CGFloat, Bool, Bool) -> Void)? {
        didSet { selectionHold.isEnabled = selection != nil }
    }
    private lazy var selectionHold = UILongPressGestureRecognizer(target: self, action: #selector(held(_:)))
    private var selectionOrigin: CGFloat?
    var tap: ((CGFloat) -> Void)?
    override init(frame: CGRect) {
        super.init(frame: frame)
        let pan = UIPanGestureRecognizer(target: self, action: #selector(panned(_:)))
        pan.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.direct.rawValue)]
        pan.maximumNumberOfTouches = 1
        let tap = UITapGestureRecognizer(target: self, action: #selector(tapped(_:)))
        selectionHold.minimumPressDuration = timelineSelectionHoldDuration
        selectionHold.allowableMovement = 8
        selectionHold.allowedTouchTypes = pan.allowedTouchTypes
        selectionHold.isEnabled = false
        pan.require(toFail: selectionHold)
        tap.allowedTouchTypes = pan.allowedTouchTypes
        tap.require(toFail: pan); tap.require(toFail: selectionHold)
        addGestureRecognizer(pan); addGestureRecognizer(tap); addGestureRecognizer(selectionHold)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    @objc private func panned(_ gesture: UIPanGestureRecognizer) {
        switch gesture.state {
        case .began, .changed: drag?(gesture.translation(in: window).x, gesture.location(in: self).x, false, false)
        case .ended: drag?(gesture.translation(in: window).x, gesture.location(in: self).x, true, false)
        case .cancelled, .failed: drag?(0, 0, true, true)
        default: break
        }
    }
    @objc private func held(_ gesture: UILongPressGestureRecognizer) {
        let x = gesture.location(in: self).x
        switch gesture.state {
        case .began:
            selectionOrigin = x
            UISelectionFeedbackGenerator().selectionChanged()
            selection?(x, x, false, false)
        case .changed:
            if let origin = selectionOrigin { selection?(origin, x, false, false) }
        case .ended:
            if let origin = selectionOrigin { selection?(origin, x, true, false) }; selectionOrigin = nil
        case .cancelled, .failed:
            if let origin = selectionOrigin { selection?(origin, x, true, true) }; selectionOrigin = nil
        default: break
        }
    }
    @objc private func tapped(_ gesture: UITapGestureRecognizer) { tap?(gesture.location(in: self).x) }
}
#endif
