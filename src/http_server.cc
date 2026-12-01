#include "http_server.h"

#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <httplib.h>

#include "api_messages.h"
#include "image_decoder.h"
#include "logging.h"
#include "svg_evaluator.h"
#include "web_index.h"  // generated: kWebIndexHtml, kWebIndexHtmlSize

namespace vectorpaste {
namespace {

// Uploads larger than this are rejected (a 2048x2048 PNG is far smaller).
constexpr std::size_t kMaxRequestBytes = 64U * 1024U * 1024U;
// Worker threads; conversions are serialised by the engine anyway, the rest
// serve the UI and status requests.
constexpr std::size_t kWorkerThreads = 4;
constexpr int kStatusBadRequest = 400;
constexpr int kStatusInternalError = 500;

constexpr std::string_view kJsonType = "application/json";
constexpr std::string_view kNdjsonType = "application/x-ndjson";

void SendJsonError(httplib::Response& response, int http_status,
                   const Error& error) {
  response.status = http_status;
  std::string line = ErrorLine(error);
  response.set_content(std::move(line), std::string(kJsonType));
}

std::string_view OutcomeName(ConversionOutcome outcome) {
  switch (outcome) {
    case ConversionOutcome::kComplete:
      return "complete";
    case ConversionOutcome::kTokenLimit:
      return "stopped at the token limit";
    case ConversionOutcome::kAborted:
      return "aborted by the client";
    case ConversionOutcome::kRepetitionLoop:
      return "stopped in a repetition loop";
  }
  return "ended";
}

std::optional<std::string> QueryParameter(const httplib::Request& request,
                                          const std::string& name) {
  if (!request.has_param(name)) return std::nullopt;
  return request.get_param_value(name);
}

// Rates the generated text; the summary line carries the result.
Result<SvgEvaluation> EvaluateGeneratedText(const RgbImage& image,
                                            std::string_view text,
                                            const CompareOptions& options) {
  const std::optional<std::string> svg = CompleteSvgMarkup(text);
  if (!svg.has_value()) {
    return Error(ErrorCode::kInvalidArgument,
                 "the generated text contains no <svg> element");
  }
  return EvaluateSvg(image, *svg, options);
}

// Streams one conversion as NDJSON. Runs on a worker thread; owns its input.
class ConversionStream {
 public:
  ConversionStream(SvgEngine& engine, RgbImage image, Temperature temperature,
                   std::optional<CompareOptions> evaluation)
      : engine_(engine),
        image_(std::move(image)),
        temperature_(temperature),
        evaluation_(evaluation) {}

  // Content provider callback; produces the whole response in one call.
  bool operator()(std::size_t /*offset*/, httplib::DataSink& sink) {
    const auto write = [&sink](const std::string& line) {
      return sink.write(line.data(), line.size());
    };
    if (!write(StatusLine(engine_.IsBusy()))) {
      return false;
    }
    std::string generated;  // kept only when an evaluation was requested
    const auto summary = engine_.Convert(
        image_, temperature_, [&](std::string_view piece) {
          if (evaluation_.has_value()) generated.append(piece);
          return write(TextLine(piece));
        });
    if (summary.ok()) {
      std::optional<Result<SvgEvaluation>> evaluation;
      if (evaluation_.has_value() &&
          summary.value().outcome != ConversionOutcome::kAborted) {
        evaluation = EvaluateGeneratedText(image_, generated, *evaluation_);
      }
      LogInfo("conversion " +
              std::string(OutcomeName(summary.value().outcome)) + ": " +
              std::to_string(summary.value().generated_tokens) + " tokens");
      if (!write(SummaryLine(summary.value(), evaluation))) {
        LogDebug("client disconnected before the summary was sent");
      }
    } else {
      LogError("conversion failed: " + summary.error().message());
      if (!write(ErrorLine(summary.error()))) {
        LogDebug("client disconnected before the error was sent");
      }
    }
    sink.done();
    return true;
  }

 private:
  SvgEngine& engine_;
  RgbImage image_;
  Temperature temperature_;
  std::optional<CompareOptions> evaluation_;  // empty: no evaluation
};

void HandleConvert(SvgEngine& engine, const httplib::Request& request,
                   httplib::Response& response) {
  auto temperature =
      ParseTemperatureParameter(QueryParameter(request, "temperature"));
  if (!temperature.ok()) {
    SendJsonError(response, kStatusBadRequest, temperature.error());
    return;
  }
  const auto evaluate =
      ParseFlagParameter("evaluate", QueryParameter(request, "evaluate"));
  if (!evaluate.ok()) {
    SendJsonError(response, kStatusBadRequest, evaluate.error());
    return;
  }
  const auto tolerance =
      ParseToleranceParameter(QueryParameter(request, "tolerance"));
  if (!tolerance.ok()) {
    SendJsonError(response, kStatusBadRequest, tolerance.error());
    return;
  }
  auto image = DecodeImageOnWhite(request.body);
  if (!image.ok()) {
    LogWarning("rejected upload from " + request.remote_addr + ": " +
               image.error().message());
    SendJsonError(response, kStatusBadRequest, image.error());
    return;
  }
  LogInfo("converting " + std::to_string(image.value().width) + "x" +
          std::to_string(image.value().height) + " image for " +
          request.remote_addr);
  response.set_header("Cache-Control", "no-cache");
  // httplib copies the provider; shared_ptr keeps the image alive once.
  auto stream = std::make_shared<ConversionStream>(
      engine, std::move(image).value(), temperature.value(),
      evaluate.value() ? std::optional(tolerance.value()) : std::nullopt);
  response.set_chunked_content_provider(
      std::string(kNdjsonType),
      [stream](std::size_t offset, httplib::DataSink& sink) {
        return (*stream)(offset, sink);
      });
}

// Content of a multipart part sent either as a file or as a plain field.
std::optional<std::string> MultipartPart(const httplib::Request& request,
                                         const std::string& name) {
  if (request.form.has_file(name)) return request.form.get_file(name).content;
  if (request.form.has_field(name)) return request.form.get_field(name);
  return std::nullopt;
}

// POST /api/evaluate, multipart/form-data with the parts "image" (the input
// image) and "svg" (the markup to rate).
void HandleEvaluate(const httplib::Request& request,
                    httplib::Response& response) {
  if (!request.is_multipart_form_data()) {
    SendJsonError(response, kStatusBadRequest,
                  Error(ErrorCode::kInvalidArgument,
                        "expected multipart/form-data with the parts "
                        "'image' and 'svg'"));
    return;
  }
  const std::optional<std::string> image_bytes = MultipartPart(request, "image");
  const std::optional<std::string> svg = MultipartPart(request, "svg");
  if (!image_bytes.has_value() || !svg.has_value()) {
    SendJsonError(response, kStatusBadRequest,
                  Error(ErrorCode::kInvalidArgument,
                        "the parts 'image' and 'svg' are required"));
    return;
  }
  const auto tolerance =
      ParseToleranceParameter(QueryParameter(request, "tolerance"));
  if (!tolerance.ok()) {
    SendJsonError(response, kStatusBadRequest, tolerance.error());
    return;
  }
  const auto image = DecodeImageOnWhite(*image_bytes);
  if (!image.ok()) {
    SendJsonError(response, kStatusBadRequest, image.error());
    return;
  }
  const auto evaluation =
      EvaluateSvg(image.value(), *svg, tolerance.value());
  if (!evaluation.ok()) {
    LogWarning("evaluation failed for " + request.remote_addr + ": " +
               evaluation.error().message());
    SendJsonError(response, kStatusBadRequest, evaluation.error());
    return;
  }
  LogDebug("evaluated SVG in " +
           std::to_string(evaluation.value().duration.count()) + " s");
  response.set_content(EvaluationJson(evaluation.value()),
                       std::string(kJsonType));
}

void RegisterRoutes(httplib::Server& server, const ServerConfig& config,
                    SvgEngine& engine) {
  server.Get("/", [](const httplib::Request&, httplib::Response& response) {
    response.set_content(reinterpret_cast<const char*>(kWebIndexHtml),
                         kWebIndexHtmlSize, "text/html; charset=utf-8");
  });
  server.Get("/api/status", [&config, &engine](const httplib::Request&,
                                               httplib::Response& response) {
    response.set_content(
        ServerStatusJson(config.model_path, engine.IsBusy(), config.max_tokens),
        std::string(kJsonType));
  });
  server.Post("/api/convert",
              [&engine](const httplib::Request& request,
                        httplib::Response& response) {
                HandleConvert(engine, request, response);
              });
  server.Post("/api/evaluate", HandleEvaluate);
  // System boundary: translate any exception from a handler into a 500.
  server.set_exception_handler([](const httplib::Request& request,
                                  httplib::Response& response,
                                  const std::exception_ptr& exception) {
    std::string what = "unknown exception";
    try {
      std::rethrow_exception(exception);
    } catch (const std::exception& e) {
      what = e.what();
    } catch (...) {
    }
    LogError("unhandled exception in " + request.path + ": " + what);
    SendJsonError(response, kStatusInternalError,
                  Error(ErrorCode::kIoError, "internal server error"));
  });
}

}  // namespace

Status RunHttpServer(const ServerConfig& config, SvgEngine& engine) {
  httplib::Server server;
  server.set_payload_max_length(kMaxRequestBytes);
  // httplib's API requires a raw pointer here; the server takes ownership.
  server.new_task_queue = [] { return new httplib::ThreadPool(kWorkerThreads); };
  RegisterRoutes(server, config, engine);

  if (!server.bind_to_port(config.host, config.port)) {
    return Error(ErrorCode::kIoError,
                 "cannot listen on " + config.host + ":" +
                     std::to_string(config.port) + " (port in use?)");
  }
  const std::string shown_host =
      config.host == "0.0.0.0" ? "localhost" : config.host;
  LogInfo("ready: open http://" + shown_host + ":" +
          std::to_string(config.port) + "/ in your browser");
  if (!server.listen_after_bind()) {
    return Error(ErrorCode::kIoError, "HTTP server stopped unexpectedly");
  }
  return Status::Ok();
}

}  // namespace vectorpaste
