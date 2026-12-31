#include "platform/SkiaGL_android.h"

#include "ui/Gfx.h"

#include <algorithm>

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/egl/GrGLMakeEGLInterface.h"

namespace bk {

using namespace juce::gl;

SkiaGL::SkiaGL(juce::Component& target, std::function<void()> lost) : lost_(std::move(lost)) {
  context_.setOpenGLVersionRequired(juce::OpenGLContext::openGL3_2);
  context_.setRenderer(this);
  // Os campos de texto (JUCE) continuam por cima do desenho.
  context_.setComponentPaintingEnabled(true);
  context_.setContinuousRepainting(false);
  context_.attachTo(target);
}

SkiaGL::~SkiaGL() { context_.detach(); }

void SkiaGL::submit(Frame frame) {
  {
    std::scoped_lock lock(mutex_);
    if (frame.full) frames_.clear();
    frames_.push_back(std::move(frame));
  }
  context_.triggerRepaint();
}

void SkiaGL::newOpenGLContextCreated() {
  auto gl = GrGLInterfaces::MakeEGL();
  gpu_ = gl ? GrDirectContexts::MakeGL(gl) : nullptr;
  if (gpu_) gpu_->setResourceCacheLimit(96 * 1024 * 1024);
  else juce::Logger::writeToLog("[Bronze] OpenGL sem suporte ao Skia");
  juce::MessageManager::callAsync(lost_);
}

void SkiaGL::openGLContextClosing() {
  screen_.reset();
  if (gpu_) gpu_->releaseResourcesAndAbandonContext();
  gpu_.reset();
}

void SkiaGL::renderOpenGL() {
  if (!gpu_) return;
  std::vector<Frame> frames;
  {
    std::scoped_lock lock(mutex_);
    frames.swap(frames_);
  }
  gpu_->resetContext();
  for (const auto& frame : frames) {
    if (!screen_ || screen_->width() != frame.width || screen_->height() != frame.height) {
      if (!frame.full) continue;  // desenho parcial do tamanho antigo
      screen_ = SkSurfaces::RenderTarget(gpu_.get(), skgpu::Budgeted::kNo,
                                         SkImageInfo::Make(frame.width, frame.height, kRGBA_8888_SkColorType, kPremul_SkAlphaType, workingColorSpace()));
      if (!screen_) return;
    }
    auto* canvas = screen_->getCanvas();
    canvas->save();
    canvas->clipRegion(frame.region);
    canvas->clear(SK_ColorBLACK);
    canvas->drawPicture(frame.picture);
    canvas->restore();
  }
  if (!screen_) return;
  // Do espaço de trabalho (P3) para o sRGB da tela do aparelho.
  GLint framebuffer = 0, viewport[4] = {};
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
  glGetIntegerv(GL_VIEWPORT, viewport);
  GrGLFramebufferInfo info;
  info.fFBOID = static_cast<GrGLuint>(framebuffer);
  info.fFormat = GL_RGBA8;
  // A janela pode ter um pixel a mais que o desenho (arredondamento): o topo do desenho fica no topo dela.
  const auto target = GrBackendRenderTargets::MakeGL(std::max(viewport[2], screen_->width()), std::max(viewport[3], screen_->height()), 0, 0, info);
  auto window = SkSurfaces::WrapBackendRenderTarget(gpu_.get(), target, kBottomLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType,
                                                    SkColorSpace::MakeSRGB(), nullptr);
  if (!window) return;
  SkPaint copy;
  copy.setBlendMode(SkBlendMode::kSrc);
  window->getCanvas()->clear(SK_ColorBLACK);
  window->getCanvas()->drawImage(screen_->makeImageSnapshot(), 0, 0, SkSamplingOptions(), &copy);
  gpu_->flushAndSubmit(window.get());
  // O JUCE desenha os campos de texto em seguida, com o estado dele.
  glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
  glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  glBindSampler(0, 0);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_STENCIL_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glActiveTexture(GL_TEXTURE0);
}

}  // namespace bk
