#pragma once

// Android: o desenho é gravado (SkPicture) na thread da interface e pintado pela placa de vídeo na
// thread do OpenGL, numa memória que guarda a tela inteira; assim só o que mudou é refeito e um quadro
// pesado não atrasa o toque.

#include <juce_opengl/juce_opengl.h>

#include "include/core/SkPicture.h"
#include "include/core/SkRegion.h"
#include "include/gpu/ganesh/GrDirectContext.h"

#include "include/core/SkSurface.h"

#include <functional>
#include <mutex>
#include <vector>

namespace bk {

class SkiaGL final : private juce::OpenGLRenderer {
public:
  /// `lost`: a memória de vídeo foi refeita (app voltou do fundo): quem desenha manda a tela inteira.
  SkiaGL(juce::Component& target, std::function<void()> lost);
  ~SkiaGL() override;

  struct Frame {
    sk_sp<SkPicture> picture;
    SkRegion region;  // pixels que este desenho refaz
    int width = 0, height = 0;
    bool full = false;
  };
  void submit(Frame frame);

private:
  void newOpenGLContextCreated() override;
  void renderOpenGL() override;
  void openGLContextClosing() override;

  juce::OpenGLContext context_;
  std::function<void()> lost_;
  std::mutex mutex_;
  std::vector<Frame> frames_;
  // Só na thread do OpenGL:
  sk_sp<GrDirectContext> gpu_;
  sk_sp<SkSurface> screen_;
};

}  // namespace bk
