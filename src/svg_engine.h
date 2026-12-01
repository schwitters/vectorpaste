// Image-to-SVG inference with baidu/Unlimited-SVG on top of llama.cpp
// (libllama for the language model, libmtmd for the vision encoder).

#ifndef UNLIMITED_SVG_SVG_ENGINE_H_
#define UNLIMITED_SVG_SVG_ENGINE_H_

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>

#include "conversion_types.h"
#include "image_decoder.h"
#include "status.h"

namespace unlimited_svg {

struct EngineOptions {
  std::filesystem::path model_path;
  std::filesystem::path mmproj_path;
  std::uint32_t gpu_layers = 0;
  std::uint32_t context_size = 0;
  std::uint32_t max_tokens = 0;
  std::uint32_t threads = 0;  // 0 = automatic
  std::uint32_t loop_min_bytes = 0;  // repetition loop detection, 0 = off
  bool print_timings = false;
};

class SvgEngine {
 public:
  // Loads model and projector. Logs go through the central logger.
  [[nodiscard]] static Result<std::unique_ptr<SvgEngine>> Create(
      const EngineOptions& options);

  // Construction token: only Create() can make one, so every engine is fully
  // initialised. Public so that std::make_unique can be used.
  class ConstructionKey {
   private:
    friend class SvgEngine;
    ConstructionKey() = default;
  };
  struct Handles;  // llama.cpp objects, see svg_engine.cc
  SvgEngine(ConstructionKey key, EngineOptions options,
            std::unique_ptr<Handles> handles);

  ~SvgEngine();
  SvgEngine(const SvgEngine&) = delete;
  SvgEngine& operator=(const SvgEngine&) = delete;

  // Converts one image. Calls are serialised; a second caller waits.
  [[nodiscard]] Result<ConversionSummary> Convert(const RgbImage& image,
                                                  Temperature temperature,
                                                  const PieceSink& sink);

  // True while a conversion is running.
  [[nodiscard]] bool IsBusy() const { return busy_.load(); }

 private:
  EngineOptions options_;
  std::unique_ptr<Handles> handles_;
  std::mutex convert_mutex_;
  std::atomic<bool> busy_{false};
};

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_SVG_ENGINE_H_
