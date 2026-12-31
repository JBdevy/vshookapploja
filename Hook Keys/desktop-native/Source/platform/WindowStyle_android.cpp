#define JUCE_CORE_INCLUDE_JNI_HELPERS 1

#include "platform/WindowStyle.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace bk {

// No Android o app ocupa a tela inteira: não há barra de título.
void applyDarkTitleBar(juce::Component&) {}
void setTitleBarColor(juce::Component&, unsigned int) {}
void setTitleBarPicture(juce::Component&, const std::vector<unsigned char>&, int, int) {}

juce::BorderSize<int> cameraCutout() {
  auto* env = juce::getEnv();
  const auto activity = juce::getMainActivity();
  if (activity == nullptr) return {};
  auto call = [env](jobject target, const char* name, const char* signature) {
    const juce::LocalRef<jclass> type(env->GetObjectClass(target));
    return juce::LocalRef<jobject>(env->CallObjectMethod(target, env->GetMethodID(type.get(), name, signature)));
  };
  const auto display = call(activity.get(), "getDisplay", "()Landroid/view/Display;");
  if (display == nullptr) return {};
  const auto cutout = call(display.get(), "getCutout", "()Landroid/view/DisplayCutout;");
  if (cutout == nullptr) return {};
  auto inset = [&](const char* name) {
    const juce::LocalRef<jclass> type(env->GetObjectClass(cutout.get()));
    return static_cast<int>(env->CallIntMethod(cutout.get(), env->GetMethodID(type.get(), name, "()I")));
  };
  return {inset("getSafeInsetTop"), inset("getSafeInsetLeft"), inset("getSafeInsetBottom"), inset("getSafeInsetRight")};
}

}  // namespace bk
