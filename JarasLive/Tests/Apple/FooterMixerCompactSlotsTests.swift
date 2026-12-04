import SwiftUI
import AppKit

private typealias FooterMixerStripContentKey = Int
private final class FooterMixerHostingView: NSHostingView<AnyView> {
    func registerChannelGeometry(_ view: FooterMixerStripGeometryView) {}
}
private struct NativeLibraryTrackDrop {
    static let type = NSPasteboard.PasteboardType("fixture")
    static let types = [type]
    func operation(for sender: NSDraggingInfo, in view: NSView) -> NSDragOperation { [] }
    func perform(_ sender: NSDraggingInfo, in view: NSView) -> Bool { false }
}
private extension View {
    func workspaceControlsAppearActive() -> some View { self }
}

// PRODUCTION_CHANNEL_GEOMETRY

for height: CGFloat in [230, 500, 740] {
    let strip = FooterMixerStripLayout(height: max(height, FooterMixerStripLayout.focusedMinimumHeight))
    let slots = FooterSlotSectionsLayout(height: strip.slotsHeight, hasRouting: true,
                                         secondRow: true, separatedRouting: false)
    precondition(strip.controlsHeight == FooterMixerStripLayout.standardControlsHeight,
                 "The item card must keep the Track-I fader at its normal height")
    precondition(slots.pluginsHeight >= 3 * 21 - 2 && slots.outputsHeight >= 40 &&
                 slots.dividerHeight >= FooterSlotSectionsLayout.bypassRowHeight + FooterSlotSectionsLayout.secondRowHeight,
                 "Both Track-I strips need their FX slots, bypass and routing beneath the item card")
}

for height: CGFloat in [410, 500] {
    let focused = FooterMixerStripLayout(height: height, iconHeight: 40)
    let horizontal = FooterMixerStripLayout(height: height, iconHeight: 40, expandsRails: true)
    precondition(horizontal.controlsHeight > focused.controlsHeight)
    let slots = FooterSlotSectionsLayout(height: horizontal.slotsHeight, hasRouting: true,
                                        secondRow: true, separatedRouting: true)
    precondition(slots.pluginsHeight >= 19 && slots.outputsHeight >= 19)
    precondition(slots.dividerHeight >= FooterSlotSectionsLayout.bypassRowHeight + FooterSlotSectionsLayout.secondRowHeight,
                 "Longer rails must leave Copy/Paste visible")
}

// The last routing button sits directly above the VU on iPad. Extra height
// belongs to FX slots, including on strips that only have the Main output.
for routingHeight: CGFloat in [19, 40, 70, 112] {
    for available: CGFloat in [380, 650, 920] {
        let slots = FooterSlotSectionsLayout(height: available, hasRouting: true, secondRow: true,
            separatedRouting: true, routingContentHeight: routingHeight, routingBottomInset: 2)
        precondition(slots.outputsHeight == routingHeight + 2)
        precondition(slots.pluginsHeight + slots.dividerHeight + slots.outputsHeight == available)
    }
}

private struct Slot: NSViewRepresentable {
    let tag: Int
    func makeNSView(context: Context) -> NSButton { NSButton() }
    func updateNSView(_ button: NSButton, context: Context) { button.tag = tag }
}
@MainActor private func button(_ root: NSView) -> NSButton? {
    if let hit = root as? NSButton { return hit }
    return root.subviews.lazy.compactMap(button).first
}
MainActor.assumeIsolated {
    _ = NSApplication.shared
    let rect = NSRect(x: -20000, y: -20000, width: 85, height: 724)
    let window = NSWindow(contentRect: rect, styleMask: [.borderless], backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    let geometry = FooterMixerStripGeometryView()
    geometry.setViewportHeight(230)
    func update(_ value: Int) {
        geometry.update(iconHeight: 0, slots: AnyView(Slot(tag: value)), contentKey: value) { _ in AnyView(Color.gray) }
    }
    func settle() {
        for _ in 0..<3 { geometry.layoutSubtreeIfNeeded(); RunLoop.main.run(until: Date().addingTimeInterval(0.015)) }
    }
    update(1)
    window.contentView = geometry
    window.orderBack(nil)
    defer { window.orderOut(nil) }
    settle()
    precondition(geometry.subviews.count == 1, "The zero-height FX/Sends region must not create a hosting tree")
    update(2)
    geometry.setViewportHeight(360); settle()
    let slots = geometry.subviews.first { button($0)?.tag == 2 }
    precondition(slots != nil && slots?.isHidden == false, "Expanding a channel must install its latest controls immediately")
    geometry.setViewportHeight(230); settle()
    precondition(slots?.isHidden == true)
    update(3)
    geometry.setViewportHeight(380); settle()
    precondition(geometry.subviews.count == 2 && slots.map { button($0)?.tag == 3 } == true,
                 "A hidden channel must reuse its existing host with updated controls when expanded")
    print("COMPACT_HOZ_CHANNEL_SKIPS_HIDDEN_FX_HOST_AND_RETAINS_EXPANDED_CONTROLS_OK")

    var chosen: [String] = []
    let submenu = NSMenu(title: "Reverb")
    let source = FooterPluginSubmenu(entries: [("native:Reverb", "Reverb"), ("vst3:123", "Reverb")]) {
        chosen.append($0)
    }
    submenu.delegate = source
    precondition(submenu.numberOfItems == 0)
    source.menuNeedsUpdate(submenu)
    source.menuNeedsUpdate(submenu)
    precondition(submenu.numberOfItems == 2)
    for item in submenu.items {
        precondition(NSApp.sendAction(item.action!, to: item.target, from: item))
    }
    precondition(chosen == ["native:Reverb", "vst3:123"])
    print("HOZ_FX_SUBMENU_PRESERVES_ORDER_AND_DISTINCT_PLUGIN_IDENTITIES_OK")
}
