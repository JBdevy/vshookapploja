#include "platform/WindowStyle.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX  // o windows.h não pode virar std::min/std::max em macro
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace bk {

void applyDarkTitleBar(juce::Component& window) {
#if JUCE_WINDOWS
  auto* peer = window.getPeer();
  if (peer == nullptr) return;
  auto hwnd = static_cast<HWND>(peer->getNativeHandle());
  const BOOL dark = TRUE;
  // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Windows 10 20H1+); 19 nas versões anteriores.
  if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark)))) DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
  // Legenda preta no Windows 11 (DWMWA_CAPTION_COLOR = 35); o Windows 10 ignora.
  const COLORREF black = RGB(0, 0, 0);
  DwmSetWindowAttribute(hwnd, 35, &black, sizeof(black));
#else
  juce::ignoreUnused(window);
#endif
}

void setTitleBarColor(juce::Component& window, unsigned int rgb) {
#if JUCE_WINDOWS
  auto* peer = window.getPeer();
  if (peer == nullptr) return;
  auto hwnd = static_cast<HWND>(peer->getNativeHandle());
  const COLORREF color = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
  DwmSetWindowAttribute(hwnd, 35, &color, sizeof(color));
#else
  juce::ignoreUnused(window, rgb);
#endif
}

void setTitleBarPicture(juce::Component& window, const std::vector<unsigned char>& bgra, int width, int height) {
  juce::ignoreUnused(window, bgra, width, height);
}

}  // namespace bk
