// CAM no Android: a câmera pelo Camera2, o vídeo H.264 e o áudio AAC pelo MediaCodec e o MP4 pelo
// MediaMuxer (tudo do sistema, pelo NDK). O vídeo pronto vai direto para a Galeria.

#define JUCE_CORE_INCLUDE_JNI_HELPERS 1

#include "platform/Camera.h"

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <camera/NdkCameraManager.h>
#include <fcntl.h>
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaMuxer.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>

namespace bk::cam {

double hostSeconds() {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) / 1e9;
}

namespace {

Access access(juce::RuntimePermissions::PermissionID permission) {
  return juce::RuntimePermissions::isGranted(permission) ? Access::granted : Access::unknown;
}

void request(juce::RuntimePermissions::PermissionID permission, std::function<void(bool)> done) {
  juce::RuntimePermissions::request(permission, [done = std::move(done)](bool granted) {
    juce::MessageManager::callAsync([done, granted] { if (done) done(granted); });
  });
}

}  // namespace

Access cameraAccess() { return access(juce::RuntimePermissions::camera); }
Access microphoneAccess() { return access(juce::RuntimePermissions::recordAudio); }
void requestCameraAccess(std::function<void(bool)> done) { request(juce::RuntimePermissions::camera, std::move(done)); }
void requestMicrophoneAccess(std::function<void(bool)> done) { request(juce::RuntimePermissions::recordAudio, std::move(done)); }

namespace {

/// Divide um quadro em faixas e trabalha em todas ao mesmo tempo (a conversão de cor é a parte pesada).
class Strips {
public:
  static Strips& shared() {
    static Strips strips;
    return strips;
  }

  /// Chama `work(primeira, última + 1)` cobrindo as linhas de 0 a `rows`, sempre em blocos pares.
  void run(int rows, const std::function<void(int, int)>& work) {
    const std::lock_guard<std::mutex> one(running_);
    // Pedaços pequenos: os núcleos rápidos do celular fazem mais e não esperam os lentos.
    const int step = 32;
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      work_ = &work;
      rows_ = rows;
      step_ = step;
      next_ = 0;
      busy_ = static_cast<int>(threads_.size());
      ++round_;
    }
    wake_.notify_all();
    consume(work);
    std::unique_lock<std::mutex> lock(mutex_);
    done_.wait(lock, [this] { return busy_ == 0; });
    work_ = nullptr;
  }

private:
  Strips() {
    for (int i = 0; i < 5; ++i) threads_.emplace_back([this] { loop(); });
  }
  ~Strips() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    wake_.notify_all();
    for (auto& thread : threads_) thread.join();
  }
  void consume(const std::function<void(int, int)>& work) {
    for (;;) {
      const int first = next_.fetch_add(step_);
      if (first >= rows_) return;
      work(first, std::min(rows_, first + step_));
    }
  }
  void loop() {
    int seen = 0;
    for (;;) {
      const std::function<void(int, int)>* work = nullptr;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock, [&] { return stopping_ || round_ != seen; });
        if (stopping_) return;
        seen = round_;
        work = work_;
      }
      if (work != nullptr) consume(*work);
      const std::lock_guard<std::mutex> lock(mutex_);
      if (--busy_ == 0) done_.notify_all();
    }
  }

  std::vector<std::thread> threads_;
  std::mutex running_, mutex_;
  std::condition_variable wake_, done_;
  const std::function<void(int, int)>* work_ = nullptr;
  std::atomic<int> next_{0};
  int rows_ = 0, step_ = 16, busy_ = 0, round_ = 0;
  bool stopping_ = false;
};

inline std::uint8_t clamp8(int value) { return static_cast<std::uint8_t>(value < 0 ? 0 : value > 255 ? 255 : value); }

/// Imagem da câmera (luz e cor separadas, deitada como o sensor).
struct Planes {
  const std::uint8_t *y = nullptr, *u = nullptr, *v = nullptr;
  int yStride = 0, colorStride = 0, colorStep = 1;
  int width = 0, height = 0;
};

/// Põe a imagem de pé (`turn` graus no sentido do relógio), espelha se pedir e converte para BGRA.
void convert(const Planes& in, int turn, bool mirror, std::uint8_t* out, int outWidth, int outHeight) {
  // Ponto da saída (x, y) → ponto do sensor.
  int x0 = 0, xx = 0, xy = 0, y0 = 0, yx = 0, yy = 0;
  switch (turn) {
    case 90: xy = 1; y0 = in.height - 1; yx = -1; break;
    case 180: x0 = in.width - 1; xx = -1; y0 = in.height - 1; yy = -1; break;
    case 270: x0 = in.width - 1; xy = -1; yx = 1; break;
    default: xx = 1; yy = 1; break;
  }
  if (mirror) {
    x0 += (outWidth - 1) * xx;
    y0 += (outWidth - 1) * yx;
    xx = -xx;
    yx = -yx;
  }
  const int lightStep = yx * in.yStride + xx;
  Strips::shared().run(outHeight, [&](int first, int last) {
    // Em blocos: com a imagem girada, cada ponto da linha está numa linha diferente do sensor.
    constexpr int block = 32;
    for (int top = first; top < last; top += block) {
      const int bottom = std::min(last, top + block);
      for (int left = 0; left < outWidth; left += block) {
        const int right = std::min(outWidth, left + block);
        for (int row = top; row < bottom; ++row) {
          std::uint8_t* pixel = out + (static_cast<std::size_t>(row) * static_cast<std::size_t>(outWidth) + static_cast<std::size_t>(left)) * 4;
          int sx = x0 + left * xx + row * xy, sy = y0 + left * yx + row * yy;
          const std::uint8_t* light = in.y + sy * in.yStride + sx;
          for (int column = left; column < right; column += 2) {
            const int color = (sy >> 1) * in.colorStride + (sx >> 1) * in.colorStep;
            const int u = in.u[color] - 128, v = in.v[color] - 128;
            const int red = (359 * v) >> 8, green = (88 * u + 183 * v) >> 8, blue = (454 * u) >> 8;
            const int count = std::min(2, right - column);
            for (int i = 0; i < count; ++i) {
              const int y = *light;
              pixel[0] = clamp8(y + blue);
              pixel[1] = clamp8(y - green);
              pixel[2] = clamp8(y + red);
              pixel[3] = 255;
              pixel += 4;
              light += lightStep;
            }
            sx += 2 * xx;
            sy += 2 * yx;
          }
        }
      }
    }
  });
}

/// Graus que a tela está girada (0 = em pé); a tela do CAM atualiza a cada quadro.
std::atomic<int> screenTurn{90};

// MARK: câmera (Camera2)

class AndroidCapture final : public Capture {
public:
  AndroidCapture() : manager_(ACameraManager_create()) { find(); }
  ~AndroidCapture() override {
    close();
    if (manager_ != nullptr) ACameraManager_delete(manager_);
  }

  std::vector<CameraInfo> cameras() override {
    std::vector<CameraInfo> list;
    for (const auto& item : items_) list.push_back({item.name, item.front});
    return list;
  }

  std::vector<int> qualities(int camera) override {
    return camera >= 0 && camera < static_cast<int>(items_.size()) ? items_[static_cast<std::size_t>(camera)].heights : std::vector<int>{};
  }

  bool open(int camera, int height) override {
    close();
    denied_ = false;
    if (manager_ == nullptr || camera < 0 || camera >= static_cast<int>(items_.size())) return false;
    const Item& item = items_[static_cast<std::size_t>(camera)];
    if (std::find(item.heights.begin(), item.heights.end(), height) == item.heights.end()) return false;
    current_ = item;

    ACameraDevice_StateCallbacks deviceEvents{this, [](void*, ACameraDevice*) {}, [](void*, ACameraDevice*, int) {}};
    const auto opened = ACameraManager_openCamera(manager_, item.id.c_str(), &deviceEvents, &device_);
    if (opened != ACAMERA_OK || device_ == nullptr) {
      denied_ = opened == ACAMERA_ERROR_PERMISSION_DENIED;
      device_ = nullptr;
      return false;
    }
    if (AImageReader_new(height * 16 / 9, height, AIMAGE_FORMAT_YUV_420_888, 3, &reader_) != AMEDIA_OK) {
      close();
      return false;
    }
    {
      const std::lock_guard<std::mutex> lock(frameMutex_);
      delivering_ = true;
    }
    AImageReader_ImageListener listener{this, [](void* self, AImageReader* reader) { static_cast<AndroidCapture*>(self)->deliver(reader); }};
    AImageReader_setImageListener(reader_, &listener);
    ANativeWindow* window = nullptr;
    AImageReader_getWindow(reader_, &window);

    ACameraCaptureSession_stateCallbacks sessionEvents{this, [](void*, ACameraCaptureSession*) {}, [](void*, ACameraCaptureSession*) {},
                                                       [](void*, ACameraCaptureSession*) {}};
    bool ok = window != nullptr && ACaptureSessionOutputContainer_create(&outputs_) == ACAMERA_OK &&
              ACaptureSessionOutput_create(window, &output_) == ACAMERA_OK && ACaptureSessionOutputContainer_add(outputs_, output_) == ACAMERA_OK &&
              ACameraDevice_createCaptureRequest(device_, TEMPLATE_RECORD, &request_) == ACAMERA_OK &&
              ACameraOutputTarget_create(window, &target_) == ACAMERA_OK && ACaptureRequest_addTarget(request_, target_) == ACAMERA_OK;
    if (ok) {
      ACaptureRequest_setEntry_i32(request_, ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, 2, item.rate.data());
      ok = ACameraDevice_createCaptureSession(device_, outputs_, &sessionEvents, &session_) == ACAMERA_OK &&
           ACameraCaptureSession_setRepeatingRequest(session_, nullptr, 1, &request_, nullptr) == ACAMERA_OK;
    }
    if (!ok) close();
    return ok;
  }

  void close() override {
    {
      // Espera o quadro que está sendo entregue; depois disto nenhum outro chega.
      const std::lock_guard<std::mutex> lock(frameMutex_);
      delivering_ = false;
    }
    if (session_ != nullptr) {
      ACameraCaptureSession_stopRepeating(session_);
      ACameraCaptureSession_close(session_);
      session_ = nullptr;
    }
    if (device_ != nullptr) {
      ACameraDevice_close(device_);
      device_ = nullptr;
    }
    if (request_ != nullptr) {
      ACaptureRequest_free(request_);
      request_ = nullptr;
    }
    if (target_ != nullptr) {
      ACameraOutputTarget_free(target_);
      target_ = nullptr;
    }
    if (output_ != nullptr) {
      ACaptureSessionOutput_free(output_);
      output_ = nullptr;
    }
    if (outputs_ != nullptr) {
      ACaptureSessionOutputContainer_free(outputs_);
      outputs_ = nullptr;
    }
    if (reader_ != nullptr) {
      AImageReader_setImageListener(reader_, nullptr);
      AImageReader_delete(reader_);
      reader_ = nullptr;
    }
  }

  bool denied() const override { return denied_; }

private:
  struct Item {
    std::string id, name;
    bool front = false;
    int sensorTurn = 90;
    bool bootClock = false;
    std::array<int, 2> rate{30, 30};
    std::vector<int> heights;
  };

  /// A frontal primeiro, depois a traseira principal e as externas. As outras lentes de trás (macro, fundo)
  /// ficam de fora: o Android já mostra a principal na frente delas.
  void find() {
    ACameraIdList* ids = nullptr;
    if (manager_ == nullptr || ACameraManager_getCameraIdList(manager_, &ids) != ACAMERA_OK || ids == nullptr) return;
    std::optional<Item> front, back;
    std::vector<Item> external;
    for (int i = 0; i < ids->numCameras; ++i) {
      ACameraMetadata* info = nullptr;
      if (ACameraManager_getCameraCharacteristics(manager_, ids->cameraIds[i], &info) != ACAMERA_OK || info == nullptr) continue;
      Item item;
      item.id = ids->cameraIds[i];
      ACameraMetadata_const_entry entry{};
      const int facing = ACameraMetadata_getConstEntry(info, ACAMERA_LENS_FACING, &entry) == ACAMERA_OK ? entry.data.u8[0] : ACAMERA_LENS_FACING_EXTERNAL;
      item.front = facing == ACAMERA_LENS_FACING_FRONT;
      if (ACameraMetadata_getConstEntry(info, ACAMERA_SENSOR_ORIENTATION, &entry) == ACAMERA_OK) item.sensorTurn = entry.data.i32[0];
      if (ACameraMetadata_getConstEntry(info, ACAMERA_SENSOR_INFO_TIMESTAMP_SOURCE, &entry) == ACAMERA_OK)
        item.bootClock = entry.data.u8[0] == ACAMERA_SENSOR_INFO_TIMESTAMP_SOURCE_REALTIME;
      if (ACameraMetadata_getConstEntry(info, ACAMERA_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, &entry) == ACAMERA_OK) {
        // 30 por segundo, podendo baixar até 24 no escuro.
        int best = -1;
        for (std::uint32_t at = 0; at + 1 < entry.count; at += 2) {
          const int low = entry.data.i32[at], high = entry.data.i32[at + 1];
          const int score = high != 30 ? -1 : low == 24 ? 100 : low > 24 ? 90 - low : low;
          if (score > best) { best = score; item.rate = {low, high}; }
        }
      }
      if (ACameraMetadata_getConstEntry(info, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &entry) == ACAMERA_OK) {
        // Até 1080p: a junção com o teclado é feita no processador e o 4K não acompanha 30 quadros.
        for (const int height : {720, 1080})
          for (std::uint32_t at = 0; at + 3 < entry.count; at += 4)
            if (entry.data.i32[at] == AIMAGE_FORMAT_YUV_420_888 && entry.data.i32[at + 1] == height * 16 / 9 && entry.data.i32[at + 2] == height &&
                entry.data.i32[at + 3] == ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT) {
              item.heights.push_back(height);
              break;
            }
      }
      ACameraMetadata_free(info);
      if (item.heights.empty()) continue;
      item.name = item.front ? "Frontal" : facing == ACAMERA_LENS_FACING_BACK ? "Traseira" : "Externa";
      if (item.front) { if (!front) front = item; }
      else if (facing == ACAMERA_LENS_FACING_BACK) { if (!back) back = item; }
      else external.push_back(item);
    }
    ACameraManager_deleteCameraIdList(ids);
    if (front) items_.push_back(*front);
    if (back) items_.push_back(*back);
    items_.insert(items_.end(), external.begin(), external.end());
  }

  void deliver(AImageReader* reader) {
    const std::lock_guard<std::mutex> lock(frameMutex_);
    if (!delivering_) return;
    AImage* image = nullptr;
    if (AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK || image == nullptr) return;
    Planes planes;
    int length = 0;
    std::int64_t stamp = 0;
    AImage_getWidth(image, &planes.width);
    AImage_getHeight(image, &planes.height);
    AImage_getTimestamp(image, &stamp);
    const bool ok = AImage_getPlaneData(image, 0, const_cast<std::uint8_t**>(&planes.y), &length) == AMEDIA_OK &&
                    AImage_getPlaneData(image, 1, const_cast<std::uint8_t**>(&planes.u), &length) == AMEDIA_OK &&
                    AImage_getPlaneData(image, 2, const_cast<std::uint8_t**>(&planes.v), &length) == AMEDIA_OK &&
                    AImage_getPlaneRowStride(image, 0, &planes.yStride) == AMEDIA_OK &&
                    AImage_getPlaneRowStride(image, 1, &planes.colorStride) == AMEDIA_OK &&
                    AImage_getPlanePixelStride(image, 1, &planes.colorStep) == AMEDIA_OK;
    if (ok) {
      const int screen = screenTurn.load();
      const int turn = ((current_.front ? current_.sensorTurn + screen : current_.sensorTurn - screen) + 360) % 360;
      const bool sideways = turn == 90 || turn == 270;
      const int width = sideways ? planes.height : planes.width, height = sideways ? planes.width : planes.height;
      pixels_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
      convert(planes, turn, current_.front, pixels_.data(), width, height);
      AImage_delete(image);
      Frame frame;
      frame.pixels = pixels_.data();
      frame.width = width;
      frame.height = height;
      frame.stride = width * 4;
      frame.time = seconds(stamp);
      frame.mirrored = false;  // a conversão já espelhou a frontal
      if (onFrame) onFrame(frame);
    } else {
      AImage_delete(image);
    }
  }

  /// Hora do sensor no relógio do hostSeconds.
  double seconds(std::int64_t stamp) const {
    const double now = hostSeconds();
    double time = static_cast<double>(stamp) / 1e9;
    if (current_.bootClock) {
      timespec boot{};
      clock_gettime(CLOCK_BOOTTIME, &boot);
      time -= static_cast<double>(boot.tv_sec) + static_cast<double>(boot.tv_nsec) / 1e9 - now;
    }
    // Aparelho com outro relógio: vale a hora em que o quadro chegou.
    return time <= now && now - time < 1.0 ? time : now - 0.05;
  }

  ACameraManager* manager_ = nullptr;
  std::vector<Item> items_;
  Item current_;
  ACameraDevice* device_ = nullptr;
  AImageReader* reader_ = nullptr;
  ACaptureSessionOutputContainer* outputs_ = nullptr;
  ACaptureSessionOutput* output_ = nullptr;
  ACaptureRequest* request_ = nullptr;
  ACameraOutputTarget* target_ = nullptr;
  ACameraCaptureSession* session_ = nullptr;
  std::atomic<bool> denied_{false};
  std::mutex frameMutex_;
  bool delivering_ = false;
  std::vector<std::uint8_t> pixels_;
};

// MARK: vídeo (MediaCodec)

struct FormatDelete { void operator()(AMediaFormat* format) const { AMediaFormat_delete(format); } };
using Format = std::unique_ptr<AMediaFormat, FormatDelete>;

class AndroidWriter final : public VideoWriter {
public:
  ~AndroidWriter() override { release(); }

  bool start(const juce::File& file, int width, int height, int bitRate) {
    width_ = width;
    height_ = height;
    pixels_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    const Format format(AMediaFormat_new());
    AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, "video/avc");
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, width);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, height);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_BIT_RATE, bitRate);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_FRAME_RATE, 30);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, 21);  // luz e cor intercalada (NV12)
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_STANDARD, 1);  // BT.709
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_RANGE, 2);     // faixa de vídeo
    AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_TRANSFER, 3);
    codec_ = AMediaCodec_createEncoderByType("video/avc");
    if (codec_ == nullptr || AMediaCodec_configure(codec_, format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK ||
        AMediaCodec_start(codec_) != AMEDIA_OK)
      return false;
    started_ = true;
    stride_ = width;
    slice_ = height;
    if (const Format input(AMediaCodec_getInputFormat(codec_)); input) {
      int value = 0;
      if (AMediaFormat_getInt32(input.get(), AMEDIAFORMAT_KEY_STRIDE, &value) && value >= width) stride_ = value;
      if (AMediaFormat_getInt32(input.get(), AMEDIAFORMAT_KEY_SLICE_HEIGHT, &value) && value >= height) slice_ = value;
    }
    descriptor_ = ::open(file.getFullPathName().toRawUTF8(), O_CREAT | O_TRUNC | O_RDWR, 0600);
    if (descriptor_ < 0) return false;
    muxer_ = AMediaMuxer_new(descriptor_, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
    return muxer_ != nullptr;
  }

  bool begin(std::uint8_t** pixels, std::ptrdiff_t* stride) override {
    if (codec_ == nullptr || failed_) return false;
    drain(0);
    if (input_ < 0) input_ = AMediaCodec_dequeueInputBuffer(codec_, 4000);
    if (input_ < 0) return false;
    *pixels = pixels_.data();
    *stride = width_ * 4;
    return true;
  }

  bool commit(double seconds) override {
    if (input_ < 0) return false;
    std::size_t capacity = 0;
    std::uint8_t* out = AMediaCodec_getInputBuffer(codec_, static_cast<std::size_t>(input_), &capacity);
    const std::size_t size = static_cast<std::size_t>(stride_) * static_cast<std::size_t>(slice_) * 3 / 2;
    if (out == nullptr || capacity < static_cast<std::size_t>(stride_) * static_cast<std::size_t>(slice_ + height_ / 2 - 1) + static_cast<std::size_t>(width_)) {
      failed_ = true;
      return false;
    }
    fill(out);
    const auto index = static_cast<std::size_t>(input_);
    input_ = -1;
    if (AMediaCodec_queueInputBuffer(codec_, index, 0, std::min(size, capacity), static_cast<std::uint64_t>(seconds * 1e6), 0) != AMEDIA_OK) {
      failed_ = true;
      return false;
    }
    drain(0);
    return !failed_;
  }

  bool finish() override {
    if (codec_ == nullptr) return false;
    if (!failed_) {
      if (input_ < 0) input_ = AMediaCodec_dequeueInputBuffer(codec_, 2000000);
      if (input_ >= 0) {
        AMediaCodec_queueInputBuffer(codec_, static_cast<std::size_t>(input_), 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
        input_ = -1;
        for (int tries = 0; tries < 300 && !ended_ && !failed_; ++tries) drain(10000);
      }
    }
    const bool ok = !failed_ && ended_ && track_ >= 0 && AMediaMuxer_stop(muxer_) == AMEDIA_OK;
    release();
    return ok;
  }

private:
  void fill(std::uint8_t* out) const {
    std::uint8_t* color = out + static_cast<std::size_t>(stride_) * static_cast<std::size_t>(slice_);
    Strips::shared().run(height_, [&](int first, int last) {
      for (int y = first; y < last; ++y) {
        const std::uint8_t* in = pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) * 4;
        std::uint8_t* light = out + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride_);
        for (int x = 0; x < width_; ++x, in += 4)
          light[x] = static_cast<std::uint8_t>(16 + ((16 * in[0] + 157 * in[1] + 47 * in[2] + 128) >> 8));
        if ((y & 1) != 0) continue;
        in = pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) * 4;
        std::uint8_t* pair = color + static_cast<std::size_t>(y / 2) * static_cast<std::size_t>(stride_);
        for (int x = 0; x + 1 < width_; x += 2, in += 8) {
          const int b = (in[0] + in[4]) / 2, g = (in[1] + in[5]) / 2, r = (in[2] + in[6]) / 2;
          pair[x] = clamp8(128 + ((112 * b - 86 * g - 26 * r + 128) >> 8));
          pair[x + 1] = clamp8(128 + ((112 * r - 102 * g - 10 * b + 128) >> 8));
        }
      }
    });
  }

  void drain(std::int64_t wait) {
    for (;;) {
      AMediaCodecBufferInfo info{};
      const auto index = AMediaCodec_dequeueOutputBuffer(codec_, &info, wait);
      if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
        const Format format(AMediaCodec_getOutputFormat(codec_));
        track_ = static_cast<int>(AMediaMuxer_addTrack(muxer_, format.get()));
        if (track_ < 0 || AMediaMuxer_start(muxer_) != AMEDIA_OK) failed_ = true;
        continue;
      }
      if (index < 0) return;
      std::size_t size = 0;
      const std::uint8_t* data = AMediaCodec_getOutputBuffer(codec_, static_cast<std::size_t>(index), &size);
      // Os dados de configuração já foram no formato da faixa.
      if (data != nullptr && info.size > 0 && track_ >= 0 && (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0 &&
          AMediaMuxer_writeSampleData(muxer_, static_cast<std::size_t>(track_), data, &info) != AMEDIA_OK)
        failed_ = true;
      if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0) ended_ = true;
      AMediaCodec_releaseOutputBuffer(codec_, static_cast<std::size_t>(index), false);
      if (ended_ || failed_) return;
    }
  }

  void release() {
    if (codec_ != nullptr) {
      if (started_) AMediaCodec_stop(codec_);
      AMediaCodec_delete(codec_);
      codec_ = nullptr;
    }
    if (muxer_ != nullptr) {
      AMediaMuxer_delete(muxer_);
      muxer_ = nullptr;
    }
    if (descriptor_ >= 0) {
      ::close(descriptor_);
      descriptor_ = -1;
    }
  }

  int width_ = 0, height_ = 0, stride_ = 0, slice_ = 0;
  std::vector<std::uint8_t> pixels_;
  AMediaCodec* codec_ = nullptr;
  AMediaMuxer* muxer_ = nullptr;
  int descriptor_ = -1, track_ = -1;
  ssize_t input_ = -1;
  bool started_ = false, failed_ = false, ended_ = false;
};

// MARK: vídeo + áudio

/// Lê a faixa de vídeo pronta, um quadro por vez.
class VideoReader {
public:
  explicit VideoReader(const juce::File& file) : descriptor_(::open(file.getFullPathName().toRawUTF8(), O_RDONLY)), extractor_(AMediaExtractor_new()) {
    if (descriptor_ < 0 || AMediaExtractor_setDataSourceFd(extractor_, descriptor_, 0, file.getSize()) != AMEDIA_OK) return;
    for (std::size_t i = 0; i < AMediaExtractor_getTrackCount(extractor_); ++i) {
      Format candidate(AMediaExtractor_getTrackFormat(extractor_, i));
      const char* mime = nullptr;
      if (!AMediaFormat_getString(candidate.get(), AMEDIAFORMAT_KEY_MIME, &mime) || std::strncmp(mime, "video/", 6) != 0) continue;
      AMediaExtractor_selectTrack(extractor_, i);
      format = std::move(candidate);
      break;
    }
    buffer_.resize(8 << 20);
  }
  ~VideoReader() {
    AMediaExtractor_delete(extractor_);
    if (descriptor_ >= 0) ::close(descriptor_);
  }

  /// Copia os quadros até `limit` (microssegundos).
  bool copy(AMediaMuxer* muxer, std::size_t track, std::int64_t limit) {
    for (;;) {
      const std::int64_t time = AMediaExtractor_getSampleTime(extractor_);
      if (time < 0 || time > limit) return true;
      const auto size = AMediaExtractor_readSampleData(extractor_, buffer_.data(), buffer_.size());
      if (size < 0) return false;
      const bool key = (AMediaExtractor_getSampleFlags(extractor_) & AMEDIAEXTRACTOR_SAMPLE_FLAG_SYNC) != 0;
      const AMediaCodecBufferInfo info{0, static_cast<std::int32_t>(size), time, key ? 1u : 0u};
      if (AMediaMuxer_writeSampleData(muxer, track, buffer_.data(), &info) != AMEDIA_OK) return false;
      AMediaExtractor_advance(extractor_);
    }
  }

  Format format;

private:
  int descriptor_ = -1;
  AMediaExtractor* extractor_ = nullptr;
  std::vector<std::uint8_t> buffer_;
};

}  // namespace

void parallelRows(int rows, const std::function<void(int, int)>& work) { Strips::shared().run(rows, work); }

std::unique_ptr<Capture> Capture::create() { return std::make_unique<AndroidCapture>(); }

std::unique_ptr<VideoWriter> VideoWriter::create(const juce::File& file, int width, int height, int bitRate) {
  auto writer = std::make_unique<AndroidWriter>();
  if (!writer->start(file, width, height, bitRate)) return nullptr;
  return writer;
}

bool mux(const juce::File& video, const std::function<int(float*, int)>& audio, const juce::File& output) {
  VideoReader reader(video);
  if (!reader.format) return false;
  const int descriptor = ::open(output.getFullPathName().toRawUTF8(), O_CREAT | O_TRUNC | O_RDWR, 0600);
  if (descriptor < 0) return false;
  AMediaMuxer* muxer = AMediaMuxer_new(descriptor, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
  AMediaCodec* codec = AMediaCodec_createEncoderByType("audio/mp4a-latm");
  const Format format(AMediaFormat_new());
  AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
  AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, 48000);
  AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, 2);
  AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_BIT_RATE, 192000);
  AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_AAC_PROFILE, 2);  // LC
  AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 16384);
  bool ok = muxer != nullptr && codec != nullptr &&
            AMediaCodec_configure(codec, format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) == AMEDIA_OK;
  const bool started = ok && AMediaCodec_start(codec) == AMEDIA_OK;
  ok = started;
  const auto videoTrack = ok ? AMediaMuxer_addTrack(muxer, reader.format.get()) : -1;
  ssize_t audioTrack = -1;
  ok = ok && videoTrack >= 0;
  std::vector<float> samples(1024 * 2);
  std::int64_t position = 0;
  bool sent = false, ended = false;
  int idle = 0;
  while (ok && !ended) {
    if (!sent) {
      const auto index = AMediaCodec_dequeueInputBuffer(codec, 5000);
      if (index >= 0) {
        std::size_t capacity = 0;
        auto* out = reinterpret_cast<std::int16_t*>(AMediaCodec_getInputBuffer(codec, static_cast<std::size_t>(index), &capacity));
        const int room = std::min(1024, static_cast<int>(capacity / 4));
        const int frames = out != nullptr ? audio(samples.data(), room) : 0;
        for (int i = 0; i < frames * 2; ++i) out[i] = static_cast<std::int16_t>(std::lround(samples[static_cast<std::size_t>(i)] * 32767.0f));
        sent = frames <= 0;
        AMediaCodec_queueInputBuffer(codec, static_cast<std::size_t>(index), 0, static_cast<std::size_t>(std::max(0, frames)) * 4,
                                     static_cast<std::uint64_t>(position * 1000000 / 48000), sent ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
        position += std::max(0, frames);
      }
    }
    for (;;) {
      AMediaCodecBufferInfo info{};
      const auto index = AMediaCodec_dequeueOutputBuffer(codec, &info, sent ? 5000 : 0);
      if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
        const Format encoded(AMediaCodec_getOutputFormat(codec));
        audioTrack = AMediaMuxer_addTrack(muxer, encoded.get());
        ok = audioTrack >= 0 && AMediaMuxer_start(muxer) == AMEDIA_OK;
        if (!ok) break;
        continue;
      }
      if (index < 0) {
        // O codificador parou de responder: não fica preso aqui.
        if (sent && ++idle > 1000) ok = false;
        break;
      }
      idle = 0;
      std::size_t size = 0;
      const std::uint8_t* data = AMediaCodec_getOutputBuffer(codec, static_cast<std::size_t>(index), &size);
      if (data != nullptr && info.size > 0 && audioTrack >= 0 && (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0) {
        // Os quadros de vídeo até aqui vão antes: as duas faixas ficam juntas no arquivo.
        ok = reader.copy(muxer, static_cast<std::size_t>(videoTrack), info.presentationTimeUs) &&
             AMediaMuxer_writeSampleData(muxer, static_cast<std::size_t>(audioTrack), data, &info) == AMEDIA_OK;
      }
      ended = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
      AMediaCodec_releaseOutputBuffer(codec, static_cast<std::size_t>(index), false);
      if (ended || !ok) break;
    }
  }
  ok = ok && audioTrack >= 0 && reader.copy(muxer, static_cast<std::size_t>(videoTrack), std::numeric_limits<std::int64_t>::max()) &&
       AMediaMuxer_stop(muxer) == AMEDIA_OK;
  if (codec != nullptr) {
    if (started) AMediaCodec_stop(codec);
    AMediaCodec_delete(codec);
  }
  if (muxer != nullptr) AMediaMuxer_delete(muxer);
  ::close(descriptor);
  if (!ok) output.deleteFile();
  return ok;
}

bool builtInAudioInput(const juce::String& deviceName) { return !deviceName.containsIgnoreCase("usb"); }

void openAppSettings() {
  auto* env = juce::getEnv();
  const auto context = juce::getAppContext();
  const jclass uriClass = env->FindClass("android/net/Uri");
  const jclass intentClass = env->FindClass("android/content/Intent");
  const jclass contextClass = env->FindClass("android/content/Context");
  const auto name = juce::LocalRef<jstring>(static_cast<jstring>(
      env->CallObjectMethod(context.get(), env->GetMethodID(contextClass, "getPackageName", "()Ljava/lang/String;"))));
  const auto address = juce::javaString("package:" + juce::juceString(name.get()));
  const auto uri = juce::LocalRef<jobject>(env->CallStaticObjectMethod(
      uriClass, env->GetStaticMethodID(uriClass, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), address.get()));
  const auto intent = juce::LocalRef<jobject>(env->NewObject(
      intentClass, env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V"),
      juce::javaString("android.settings.APPLICATION_DETAILS_SETTINGS").get(), uri.get()));
  juce::LocalRef<jobject>(env->CallObjectMethod(
      intent.get(), env->GetMethodID(intentClass, "addFlags", "(I)Landroid/content/Intent;"), 0x10000000));  // NEW_TASK
  env->CallVoidMethod(context.get(), env->GetMethodID(contextClass, "startActivity", "(Landroid/content/Intent;)V"), intent.get());
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(uriClass);
  env->DeleteLocalRef(intentClass);
  env->DeleteLocalRef(contextClass);
}

namespace {

/// Chama um método que devolve um objeto; nulo se o Java deu erro.
juce::LocalRef<jobject> callObject(JNIEnv* env, jobject target, const char* name, const char* signature, ...) {
  const juce::LocalRef<jclass> type(env->GetObjectClass(target));
  const jmethodID method = env->GetMethodID(type.get(), name, signature);
  if (method == nullptr) { env->ExceptionClear(); return juce::LocalRef<jobject>(); }
  va_list values;
  va_start(values, signature);
  jobject result = env->CallObjectMethodV(target, method, values);
  va_end(values);
  if (env->ExceptionCheck()) { env->ExceptionClear(); return juce::LocalRef<jobject>(); }
  return juce::LocalRef<jobject>(result);
}

}  // namespace

void updateScreenTurn() {
  auto* env = juce::getEnv();
  const auto activity = juce::getMainActivity();
  if (activity == nullptr) return;
  const auto display = callObject(env, activity.get(), "getDisplay", "()Landroid/view/Display;");
  if (display == nullptr) return;
  const juce::LocalRef<jclass> type(env->GetObjectClass(display.get()));
  screenTurn = 90 * env->CallIntMethod(display.get(), env->GetMethodID(type.get(), "getRotation", "()I"));
}

void setScreenRotation(ScreenRotation rotation) {
  auto* env = juce::getEnv();
  const auto activity = juce::getMainActivity();
  if (activity == nullptr) return;
  const juce::LocalRef<jclass> type(env->GetObjectClass(activity.get()));
  // ActivityInfo: SENSOR_LANDSCAPE, FULL_SENSOR e LOCKED.
  const int value = rotation == ScreenRotation::landscape ? 6 : rotation == ScreenRotation::free ? 10 : 14;
  env->CallVoidMethod(activity.get(), env->GetMethodID(type.get(), "setRequestedOrientation", "(I)V"), value);
  if (env->ExceptionCheck()) env->ExceptionClear();
}

bool saveToGallery(const juce::File& file) {
  auto* env = juce::getEnv();
  const auto resolver = callObject(env, juce::getAppContext().get(), "getContentResolver", "()Landroid/content/ContentResolver;");
  const juce::LocalRef<jclass> valuesClass(env->FindClass("android/content/ContentValues"));
  const juce::LocalRef<jclass> integerClass(env->FindClass("java/lang/Integer"));
  const juce::LocalRef<jclass> mediaClass(env->FindClass("android/provider/MediaStore$Video$Media"));
  const juce::LocalRef<jclass> resolverClass(env->FindClass("android/content/ContentResolver"));
  if (resolver == nullptr || valuesClass == nullptr || mediaClass == nullptr || resolverClass == nullptr) { env->ExceptionClear(); return false; }
  const jmethodID make = env->GetMethodID(valuesClass.get(), "<init>", "()V");
  const jmethodID putText = env->GetMethodID(valuesClass.get(), "put", "(Ljava/lang/String;Ljava/lang/String;)V");
  const jmethodID putNumber = env->GetMethodID(valuesClass.get(), "put", "(Ljava/lang/String;Ljava/lang/Integer;)V");
  auto pending = [&](jobject values, int value) {
    const juce::LocalRef<jobject> number(env->CallStaticObjectMethod(
        integerClass.get(), env->GetStaticMethodID(integerClass.get(), "valueOf", "(I)Ljava/lang/Integer;"), value));
    env->CallVoidMethod(values, putNumber, juce::javaString("is_pending").get(), number.get());
  };
  const juce::LocalRef<jobject> values(env->NewObject(valuesClass.get(), make));
  auto text = [&](const char* key, const juce::String& value) {
    env->CallVoidMethod(values.get(), putText, juce::javaString(key).get(), juce::javaString(value).get());
  };
  text("_display_name", file.getFileName());
  text("mime_type", "video/mp4");
  text("relative_path", "Movies/Bronze Keys");
  pending(values.get(), 1);
  const juce::LocalRef<jobject> folder(env->CallStaticObjectMethod(
      mediaClass.get(), env->GetStaticMethodID(mediaClass.get(), "getContentUri", "(Ljava/lang/String;)Landroid/net/Uri;"),
      juce::javaString("external_primary").get()));
  const auto uri = callObject(env, resolver.get(), "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;", folder.get(), values.get());
  if (uri == nullptr) return false;
  bool ok = false;
  if (const auto opened = callObject(env, resolver.get(), "openFileDescriptor", "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;",
                                     uri.get(), juce::javaString("w").get());
      opened != nullptr) {
    const juce::LocalRef<jclass> type(env->GetObjectClass(opened.get()));
    const int target = env->CallIntMethod(opened.get(), env->GetMethodID(type.get(), "detachFd", "()I"));
    const int source = ::open(file.getFullPathName().toRawUTF8(), O_RDONLY);
    std::vector<char> buffer(1 << 20);
    ok = source >= 0 && target >= 0;
    while (ok) {
      const auto count = ::read(source, buffer.data(), buffer.size());
      if (count == 0) break;
      ok = count > 0;
      for (ssize_t at = 0; ok && at < count;) {
        const auto wrote = ::write(target, buffer.data() + at, static_cast<std::size_t>(count - at));
        ok = wrote > 0;
        at += std::max<ssize_t>(0, wrote);
      }
    }
    if (source >= 0) ::close(source);
    if (target >= 0) ok = ::close(target) == 0 && ok;
  }
  if (ok) {
    const juce::LocalRef<jobject> ready(env->NewObject(valuesClass.get(), make));
    pending(ready.get(), 0);
    env->CallIntMethod(resolver.get(), env->GetMethodID(resolverClass.get(), "update",
                       "(Landroid/net/Uri;Landroid/content/ContentValues;Ljava/lang/String;[Ljava/lang/String;)I"),
                       uri.get(), ready.get(), nullptr, nullptr);
  } else {
    env->CallIntMethod(resolver.get(), env->GetMethodID(resolverClass.get(), "delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I"),
                       uri.get(), nullptr, nullptr);
  }
  if (env->ExceptionCheck()) { env->ExceptionClear(); ok = false; }
  return ok;
}

}  // namespace bk::cam
