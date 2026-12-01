// unlimited-svg-server: tiny local web UI that turns pasted raster images into SVG
// using baidu/Unlimited-SVG through llama.cpp (libllama + libmtmd).
//
// Routes:
//   GET  /             embedded web UI
//   GET  /api/status   model info + busy flag (JSON)
//   POST /api/convert  body = image bytes (PNG/JPEG/...), query: ?temperature=0.0
//                      response = NDJSON stream: {"t":"..."} chunks, then {"done":true,...}

#include "ggml-backend.h"
#include "llama.h"
#include "mtmd.h"
#include "mtmd-helper.h"

#include "httplib.h"
#include <nlohmann/json.hpp>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

#include "web_index.h" // generated: web_index_html[], web_index_html_len

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

struct Options {
    std::string model;
    std::string mmproj;
    std::string host       = "127.0.0.1";
    int         port       = 8765;
    int         n_gpu      = 99;
    int         n_ctx      = 32768;
    int         n_predict  = 30000;
    int         n_threads  = 0; // 0 = auto
    bool        verbose    = false;
};

// HF reference prompt is "<image> SVG:"; mtmd uses its own media marker.
std::string build_prompt() { return std::string(mtmd_default_marker()) + " SVG:"; }

void print_usage(const char * argv0) {
    std::fprintf(stderr,
        "usage: %s -m unlimited-svg-bf16.gguf --mmproj unlimited-svg-mmproj-bf16.gguf [options]\n"
        "  --host ADDR        listen address (default 127.0.0.1)\n"
        "  --port N           listen port (default 8765)\n"
        "  -ngl N             layers to offload to the GPU (default 99, 0 = CPU only)\n"
        "  -c N               context size (default 32768)\n"
        "  -n N               max generated tokens per image (default 30000)\n"
        "  -t N               CPU threads (default: auto)\n"
        "  -v                 verbose llama.cpp logging\n",
        argv0);
}

bool parse_args(int argc, char ** argv, Options & o) {
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&](const char * name) -> const char * {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing value for %s\n", name);
                std::exit(1);
            }
            return argv[++i];
        };
        if      (a == "-m" || a == "--model") o.model     = next("-m");
        else if (a == "--mmproj")             o.mmproj    = next("--mmproj");
        else if (a == "--host")               o.host      = next("--host");
        else if (a == "--port")               o.port      = std::atoi(next("--port"));
        else if (a == "-ngl")                 o.n_gpu     = std::atoi(next("-ngl"));
        else if (a == "-c")                   o.n_ctx     = std::atoi(next("-c"));
        else if (a == "-n")                   o.n_predict = std::atoi(next("-n"));
        else if (a == "-t")                   o.n_threads = std::atoi(next("-t"));
        else if (a == "-v")                   o.verbose   = true;
        else if (a == "-h" || a == "--help")  return false;
        else {
            std::fprintf(stderr, "unknown argument: %s\n", a.c_str());
            return false;
        }
    }
    return !o.model.empty() && !o.mmproj.empty();
}

std::atomic<bool> g_verbose{false};

void log_cb(ggml_log_level level, const char * text, void *) {
    if (g_verbose || level == GGML_LOG_LEVEL_ERROR || level == GGML_LOG_LEVEL_WARN) {
        std::fputs(text, stderr);
    }
}

// Length of the longest prefix of s that does not end inside a UTF-8 sequence.
size_t utf8_complete_prefix(const std::string & s) {
    size_t n = s.size();
    // look back at most 3 bytes for a lead byte
    for (size_t back = 1; back <= 4 && back <= n; back++) {
        unsigned char c = static_cast<unsigned char>(s[n - back]);
        if ((c & 0xC0) == 0x80) continue;           // continuation byte
        size_t need = (c & 0x80) == 0x00 ? 1 :
                      (c & 0xE0) == 0xC0 ? 2 :
                      (c & 0xF0) == 0xE0 ? 3 :
                      (c & 0xF8) == 0xF0 ? 4 : 1;
        return back >= need ? n : n - back;
    }
    return n;
}

// Decode any stb-supported image and composite alpha onto white (as the
// reference pipeline does), so transparent pixels do not turn black.
mtmd_bitmap * decode_image(const std::string & bytes, std::string & err) {
    int w = 0, h = 0, ch = 0;
    unsigned char * px = stbi_load_from_memory(
        reinterpret_cast<const stbi_uc *>(bytes.data()), static_cast<int>(bytes.size()), &w, &h, &ch, 4);
    if (!px) {
        err = std::string("could not decode image: ") + stbi_failure_reason();
        return nullptr;
    }
    std::vector<unsigned char> rgb(static_cast<size_t>(w) * h * 3);
    for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; i++) {
        const unsigned a = px[i * 4 + 3];
        for (int c = 0; c < 3; c++) {
            rgb[i * 3 + c] = static_cast<unsigned char>((px[i * 4 + c] * a + 255u * (255u - a) + 127u) / 255u);
        }
    }
    stbi_image_free(px);
    return mtmd_bitmap_init(static_cast<uint32_t>(w), static_cast<uint32_t>(h), rgb.data());
}

class Engine {
public:
    bool load(const Options & o) {
        opt_ = o;
        ggml_backend_load_all();

        llama_model_params mp = llama_model_default_params();
        mp.n_gpu_layers = o.n_gpu;
        model_ = llama_model_load_from_file(o.model.c_str(), mp);
        if (!model_) return false;
        vocab_ = llama_model_get_vocab(model_);

        llama_context_params cp = llama_context_default_params();
        cp.n_ctx   = static_cast<uint32_t>(o.n_ctx);
        cp.n_batch = 2048;
        if (o.n_threads > 0) {
            cp.n_threads       = o.n_threads;
            cp.n_threads_batch = o.n_threads;
        }
        ctx_ = llama_init_from_model(model_, cp);
        if (!ctx_) return false;

        mtmd_context_params mcp = mtmd_context_params_default();
        mcp.use_gpu       = o.n_gpu > 0;
        mcp.print_timings = o.verbose;
        mcp.warmup        = true;
        // f16 flash attention is noticeably less accurate for the 2048px SAM encoder
        // (rel. error ~5-9% vs ~2% without); the chunked attention keeps memory low anyway
        mcp.flash_attn_type = LLAMA_FLASH_ATTN_TYPE_DISABLED;
        if (o.n_threads > 0) mcp.n_threads = o.n_threads;
        mctx_ = mtmd_init_from_file(o.mmproj.c_str(), model_, mcp);
        if (!mctx_) return false;

        batch_ = llama_batch_ext_init(ctx_);
        return batch_ != nullptr;
    }

    ~Engine() {
        if (batch_) llama_batch_ext_free(batch_);
        if (mctx_)  mtmd_free(mctx_);
        if (ctx_)   llama_free(ctx_);
        if (model_) llama_model_free(model_);
    }

    bool busy() const { return busy_; }

    // Runs one conversion. `emit` receives text pieces; returning false aborts.
    // Returns a JSON summary (or {"error":...}).
    template <typename Emit>
    json convert(const std::string & image_bytes, float temperature, Emit && emit) {
        std::lock_guard<std::mutex> lock(mu_);
        busy_ = true;
        struct Reset { std::atomic<bool> & b; ~Reset() { b = false; } } reset{busy_};

        const auto t0 = std::chrono::steady_clock::now();

        std::string err;
        std::unique_ptr<mtmd_bitmap, decltype(&mtmd_bitmap_free)> bitmap(decode_image(image_bytes, err), mtmd_bitmap_free);
        if (!bitmap) return json{{"error", err}};

        llama_memory_clear(llama_get_memory(ctx_), true);

        const std::string prompt = build_prompt();
        mtmd_input_text text{prompt.c_str(), prompt.size(), /*add_special*/ true, /*parse_special*/ true};
        std::unique_ptr<mtmd_input_chunks, decltype(&mtmd_input_chunks_free)> chunks(mtmd_input_chunks_init(), mtmd_input_chunks_free);
        const mtmd_bitmap * bitmaps[] = {bitmap.get()};
        if (int r = mtmd_tokenize(mctx_, chunks.get(), &text, bitmaps, 1); r != 0) {
            return json{{"error", "mtmd_tokenize failed (" + std::to_string(r) + ")"}};
        }

        llama_pos n_past = 0;
        if (mtmd_helper_eval_chunks(mctx_, ctx_, chunks.get(), 0, 0,
                                    static_cast<int32_t>(llama_n_batch(ctx_)), true, &n_past) != 0) {
            return json{{"error", "failed to evaluate image"}};
        }
        const auto t_prompt = std::chrono::steady_clock::now();
        const int n_prompt = static_cast<int>(n_past);

        llama_sampler_chain_params sp = llama_sampler_chain_default_params();
        std::unique_ptr<llama_sampler, decltype(&llama_sampler_free)> smpl(llama_sampler_chain_init(sp), llama_sampler_free);
        if (temperature <= 0.0f) {
            llama_sampler_chain_add(smpl.get(), llama_sampler_init_greedy());
        } else {
            llama_sampler_chain_add(smpl.get(), llama_sampler_init_temp(temperature));
            llama_sampler_chain_add(smpl.get(), llama_sampler_init_dist(LLAMA_DEFAULT_SEED));
        }

        std::string pending;   // bytes not yet sent (may hold a partial UTF-8 sequence)
        std::string tail;      // last few chars to detect </svg>
        int  n_gen     = 0;
        bool aborted   = false;
        bool finished  = false; // saw </svg> or EOS
        auto last_flush = std::chrono::steady_clock::now();

        auto flush = [&](bool force) {
            const size_t n = force ? pending.size() : utf8_complete_prefix(pending);
            if (n == 0) return true;
            std::string out = pending.substr(0, n);
            pending.erase(0, n);
            last_flush = std::chrono::steady_clock::now();
            return emit(out);
        };

        const int n_ctx = static_cast<int>(llama_n_ctx(ctx_));
        char buf[256];
        while (n_gen < opt_.n_predict && n_past < n_ctx) {
            const llama_token tok = llama_sampler_sample(smpl.get(), ctx_, -1);
            if (llama_vocab_is_eog(vocab_, tok)) { finished = true; break; }

            const int len = llama_token_to_piece(vocab_, tok, buf, sizeof(buf), 0, false);
            if (len > 0) {
                pending.append(buf, static_cast<size_t>(len));
                tail.append(buf, static_cast<size_t>(len));
                if (tail.size() > 64) tail.erase(0, tail.size() - 64);
            }
            n_gen++;

            if (tail.find("</svg>") != std::string::npos) { finished = true; break; }

            if (std::chrono::steady_clock::now() - last_flush > std::chrono::milliseconds(60)) {
                if (!flush(false)) { aborted = true; break; }
            }

            llama_batch_ext_clear(batch_);
            const int32_t idx = llama_batch_ext_add_token(batch_, 0, tok);
            llama_batch_ext_set_pos(batch_, idx, &n_past);
            llama_batch_ext_set_output_logits(batch_, idx, true);
            if (llama_process(ctx_, LLAMA_PROCESS_TYPE_DECODE, batch_) != 0) {
                flush(true);
                return json{{"error", "decode failed"}, {"tokens", n_gen}};
            }
            n_past++;
        }
        if (!aborted) flush(true);

        const auto t1 = std::chrono::steady_clock::now();
        const double s_prompt = std::chrono::duration<double>(t_prompt - t0).count();
        const double s_gen    = std::chrono::duration<double>(t1 - t_prompt).count();
        return json{
            {"done", true},
            {"complete", finished},
            {"aborted", aborted},
            {"prompt_tokens", n_prompt},
            {"tokens", n_gen},
            {"prompt_seconds", s_prompt},
            {"gen_seconds", s_gen},
            {"tokens_per_second", s_gen > 0 ? n_gen / s_gen : 0.0},
        };
    }

private:
    Options              opt_;
    llama_model *        model_ = nullptr;
    const llama_vocab *  vocab_ = nullptr;
    llama_context *      ctx_   = nullptr;
    mtmd_context *       mctx_  = nullptr;
    llama_batch_ext *    batch_ = nullptr;
    std::mutex           mu_;
    std::atomic<bool>    busy_{false};
};

} // namespace

int main(int argc, char ** argv) {
    Options opt;
    if (!parse_args(argc, argv, opt)) {
        print_usage(argv[0]);
        return 1;
    }
    g_verbose = opt.verbose;
    llama_log_set(log_cb, nullptr);
    mtmd_helper_log_set(log_cb, nullptr);
    llama_backend_init();

    std::fprintf(stderr, "loading model ...\n");
    auto engine = std::make_unique<Engine>();
    if (!engine->load(opt)) {
        std::fprintf(stderr, "error: failed to load model/mmproj\n");
        return 1;
    }

    httplib::Server srv;
    srv.set_payload_max_length(64u * 1024u * 1024u);
    srv.new_task_queue = [] { return new httplib::ThreadPool(4); };

    srv.Get("/", [](const httplib::Request &, httplib::Response & res) {
        res.set_content(reinterpret_cast<const char *>(web_index_html), web_index_html_len, "text/html; charset=utf-8");
    });

    srv.Get("/api/status", [&](const httplib::Request &, httplib::Response & res) {
        json j{{"model", opt.model}, {"busy", engine->busy()}, {"max_tokens", opt.n_predict}};
        res.set_content(j.dump(), "application/json");
    });

    srv.Post("/api/convert", [&](const httplib::Request & req, httplib::Response & res) {
        if (req.body.empty()) {
            res.status = 400;
            res.set_content(R"({"error":"empty body, send image bytes"})", "application/json");
            return;
        }
        float temperature = 0.0f;
        if (req.has_param("temperature")) {
            temperature = std::strtof(req.get_param_value("temperature").c_str(), nullptr);
            if (!(temperature >= 0.0f && temperature <= 2.0f)) temperature = 0.0f;
        }
        auto image = std::make_shared<std::string>(req.body);

        res.set_header("Cache-Control", "no-cache");
        res.set_chunked_content_provider("application/x-ndjson",
            [&engine, image, temperature](size_t, httplib::DataSink & sink) {
                auto write_line = [&sink](const json & j) {
                    const std::string line = j.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
                    return sink.write(line.data(), line.size());
                };
                write_line(json{{"status", engine->busy() ? "queued" : "running"}});
                json summary = engine->convert(*image, temperature,
                    [&](const std::string & piece) { return write_line(json{{"t", piece}}); });
                write_line(summary);
                sink.done();
                return true;
            });
    });

    if (!srv.bind_to_port(opt.host, opt.port)) {
        std::fprintf(stderr, "error: could not listen on %s:%d (port in use?)\n", opt.host.c_str(), opt.port);
        return 1;
    }
    std::fprintf(stderr, "ready: open http://%s:%d/ in your browser\n",
                 opt.host == "0.0.0.0" ? "localhost" : opt.host.c_str(), opt.port);
    return srv.listen_after_bind() ? 0 : 1;
}
