#pragma once

// CAM (BronzeCameraStage.swift do Mac): a parte do sistema. Câmera, vídeo H.264 e a junção do vídeo
// com o áudio (AAC) num MP4. No Mac pelo AVFoundation (Camera_mac.mm); no Windows pelo Media
// Foundation (Camera_win.cpp). O resto (filtro, teclado por cima, microfone, mixagem) é C++ comum.

#include <juce_core/juce_core.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bk::cam {

/// Relógio do sistema em segundos: o mesmo dos quadros da câmera, do teclado gravado e do áudio.
double hostSeconds();

/// Trabalha nas linhas de 0 a `rows` em faixas `work(primeira, última + 1)`: no celular, em vários núcleos ao mesmo tempo.
#if JUCE_ANDROID
void parallelRows(int rows, const std::function<void(int, int)>& work);
#else
inline void parallelRows(int rows, const std::function<void(int, int)>& work) { work(0, rows); }
#endif

enum class Access { unknown, granted, denied };
/// Permissão da câmera e do microfone (Mac: privacidade do sistema; Windows: a negação aparece ao abrir).
Access cameraAccess();
Access microphoneAccess();
/// Pede a permissão; `done` volta na thread principal.
void requestCameraAccess(std::function<void(bool)> done);
void requestMicrophoneAccess(std::function<void(bool)> done);

/// Quadro da câmera: BGRA opaco, linhas de cima para baixo. Vale só durante o onFrame.
struct Frame {
  const std::uint8_t* pixels = nullptr;
  int width = 0, height = 0;
  std::ptrdiff_t stride = 0;
  double time = 0;        // hostSeconds de quando foi filmado
  bool mirrored = false;  // câmera frontal: a imagem sai espelhada, como no Mac
};

struct CameraInfo {
  std::string name;
  bool front = true;
};

class Capture {
public:
  static std::unique_ptr<Capture> create();
  virtual ~Capture() = default;
  /// A frontal primeiro (no Mac a câmera do próprio Mac), depois as externas.
  virtual std::vector<CameraInfo> cameras() = 0;
  /// Qualidades (altura: 720, 1080, 2160) que a câmera tem.
  virtual std::vector<int> qualities(int camera) = 0;
  /// Abre a câmera (fecha a anterior) na qualidade; os quadros chegam no onFrame, numa thread da câmera.
  virtual bool open(int camera, int height) = 0;
  virtual void close() = 0;
  /// A última abertura falhou por falta de permissão.
  virtual bool denied() const = 0;
  std::function<void(const Frame&)> onFrame;
};

/// Vídeo H.264 só com a imagem (o áudio entra depois, no mux).
class VideoWriter {
public:
  static std::unique_ptr<VideoWriter> create(const juce::File& file, int width, int height, int bitRate);
  virtual ~VideoWriter() = default;
  /// Memória BGRA (width x height) para o próximo quadro; false se o codificador não está pronto (o quadro é pulado).
  virtual bool begin(std::uint8_t** pixels, std::ptrdiff_t* stride) = 0;
  /// Manda o quadro preenchido; `seconds` conta do primeiro quadro (0).
  virtual bool commit(double seconds) = 0;
  /// Fecha o arquivo (espera terminar). false = falhou.
  virtual bool finish() = 0;
};

/// Junta o vídeo (copiado como está) com o áudio num MP4 (AAC 192 kbps). `audio` preenche PCM float estéreo
/// intercalado a 48 kHz e devolve quantos quadros pôs (0 = acabou).
bool mux(const juce::File& video, const std::function<int(float* interleaved, int frames)>& audio, const juce::File& output);

/// Entrada de áudio do aparelho (o microfone do Mac ou do PC) e não de uma placa.
bool builtInAudioInput(const juce::String& deviceName);

#if JUCE_ANDROID
/// A página deste app nos Ajustes do Android (permissões do microfone e da câmera).
void openAppSettings();
/// Lê para que lado a tela está virada (a imagem da câmera sai de pé); thread principal.
void updateScreenTurn();
/// O app é sempre deitado; com o CAM aberto a tela gira com o celular, e gravando fica travada.
enum class ScreenRotation { landscape, free, locked };
void setScreenRotation(ScreenRotation rotation);
/// Põe o vídeo na Galeria (pasta Bronze Keys). Demora: chame fora da thread principal.
bool saveToGallery(const juce::File& file);
#endif

}  // namespace bk::cam
