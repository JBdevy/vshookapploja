#include "platform/WindowStyle.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

namespace bk {

void applyDarkTitleBar(juce::Component& window) {
  auto* peer = window.getPeer();
  if (peer == nullptr) return;
  auto* view = static_cast<NSView*>(peer->getNativeHandle());
  NSWindow* native = view.window;
  if (native == nil) return;
  native.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  native.titlebarAppearsTransparent = YES;
  native.titleVisibility = NSWindowTitleHidden;
  native.backgroundColor = NSColor.blackColor;
}

void setTitleBarColor(juce::Component& window, unsigned int rgb) {
  auto* peer = window.getPeer();
  if (peer == nullptr) return;
  auto* view = static_cast<NSView*>(peer->getNativeHandle());
  NSWindow* native = view.window;
  if (native == nil) return;
  native.backgroundColor = [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0 green:((rgb >> 8) & 0xFF) / 255.0
                                                blue:(rgb & 0xFF) / 255.0 alpha:1.0];
}

void setTitleBarPicture(juce::Component& window, const std::vector<unsigned char>& bgra, int width, int height) {
  auto* peer = window.getPeer();
  if (peer == nullptr) return;
  auto* view = static_cast<NSView*>(peer->getNativeHandle());
  NSWindow* native = view.window;
  NSView* content = native.contentView;
  NSView* frame = content.superview;
  if (native == nil || frame == nil) return;
  static NSString* const identifier = @"bk.titlebar.picture";
  NSView* strip = nil;
  for (NSView* child in frame.subviews)
    if ([child.identifier isEqualToString:identifier]) strip = child;
  if (bgra.empty() || width <= 0 || height <= 0) {
    strip.hidden = YES;
    return;
  }
  if (strip == nil) {
    strip = [[NSView alloc] initWithFrame:NSZeroRect];
    strip.identifier = identifier;
    strip.wantsLayer = YES;
    strip.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    // Atrás dos botões da janela (a barra de título é uma vista irmã por cima), por cima da cor de fundo.
    [frame addSubview:strip positioned:NSWindowBelow relativeTo:nil];
    [strip release];  // a janela segura a vista
  }
  const CGFloat top = NSMaxY(content.frame);
  strip.frame = NSMakeRect(0, top, NSWidth(frame.bounds), std::max<CGFloat>(0, NSHeight(frame.bounds) - top));
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CFDataRef data = CFDataCreate(nullptr, bgra.data(), static_cast<CFIndex>(bgra.size()));
  CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
  CGImageRef image = CGImageCreate(static_cast<size_t>(width), static_cast<size_t>(height), 8, 32, static_cast<size_t>(width) * 4, space,
                                   kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst, provider, nullptr, false,
                                   kCGRenderingIntentDefault);
  strip.layer.contents = (__bridge id)image;
  strip.layer.contentsGravity = kCAGravityResize;
  strip.layer.contentsScale = native.backingScaleFactor;
  strip.hidden = NO;
  CGImageRelease(image);
  CGDataProviderRelease(provider);
  CFRelease(data);
  CGColorSpaceRelease(space);
}

}  // namespace bk
