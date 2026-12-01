// HTTP front end: serves the embedded web UI and the conversion API.
//
// Routes:
//   GET  /             web UI
//   GET  /api/status   model name, busy flag, token limit (JSON)
//   POST /api/convert  body = image bytes, query ?temperature=0.0 and
//                      ?evaluate=true; response = NDJSON stream (see
//                      api_messages.h)
//   POST /api/evaluate multipart/form-data: "image" + "svg"; response =
//                      quality metrics (JSON)

#ifndef UNLIMITED_SVG_HTTP_SERVER_H_
#define UNLIMITED_SVG_HTTP_SERVER_H_

#include "config.h"
#include "status.h"
#include "svg_engine.h"

namespace unlimited_svg {

// Binds to config.host:config.port and serves until the process ends.
// `engine` must outlive the call.
[[nodiscard]] Status RunHttpServer(const ServerConfig& config,
                                   SvgEngine& engine);

}  // namespace unlimited_svg

#endif  // UNLIMITED_SVG_HTTP_SERVER_H_
