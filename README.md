# vectorpaste

Local web UI and REST server (C++) for the image-to-SVG model
[baidu/Unlimited-SVG](https://huggingface.co/baidu/Unlimited-SVG): paste a raster image (Ctrl+V,
drag & drop or open a file) and get an SVG back.

This is an independent project; it is not affiliated with Baidu. The model itself, its weights and
its license come from the model authors.
Inference runs on [llama.cpp](https://github.com/ggml-org/llama.cpp) (`libllama` + `libmtmd`).
Python is only needed once, to convert the model weights.

```
Browser (web/index.html)                    vectorpaste-server (C++)
  paste image → canvas                        cpp-httplib (HTTP, Windows/Linux/macOS)
  alpha on white, max. 2048 px ── PNG ──►     stb_image → mtmd: one 2048×2048 view → 1024 image tokens
  live preview, repair, delta ◄─ NDJSON ─     llama: prompt "<image> SVG:", tokens are streamed
  copy / save
```

## Layout

| Path | Content |
|---|---|
| `src/main.cc` | Entry point: configuration, model loading, server start |
| `src/config.*` | Options from defaults, JSON config file, environment and command line |
| `src/svg_engine.*` | Inference with llama.cpp (RAII wrappers, streaming of generated text) |
| `src/conversion_types.*` | Temperature, conversion summary and other shared value types |
| `src/http_server.*`, `src/api_messages.*` | HTTP routes and NDJSON messages |
| `src/image_decoder.*` | Image decoding, alpha composited onto white |
| `src/text_stream.*` | UTF-8-safe streaming, detection of `</svg>` |
| `src/svg_evaluator.*`, `src/quality_metrics.*` | Quality rating of an SVG against its input image |
| `src/svg_rasterizer.*`, `src/image_ops.*` | SVG rendering (lunasvg), cropping and resampling |
| `src/status.h`, `src/logging.*` | `Result`/`Status` error handling, central logging |
| `web/index.html` | Web UI, embedded into the executable at build time |
| `tests/` | Unit tests (GoogleTest) and smoke tests of the executable (CTest) |
| `patches/` | Required llama.cpp changes and the llama.cpp commit they apply to |
| `cmake/` | Helper scripts: embedding the UI, applying the patch |
| `tools/compare_models.py` | Compares servers (e.g. BF16 vs. Q8_0) on an image folder via the REST API |
| `tools/rasterize_svgs.py` | Builds a test corpus by rendering existing SVG files to PNG |
| `doc/coding_c++20.md` | Coding guidelines of this project |

Not under version control: `model/` (original Hugging Face repo), `space/` (original HF Space,
reference only), `gguf/` (converted weights), `test/` (test images and outputs), `build/`.

## Third-party code

CMake fetches all dependencies with `FetchContent` at pinned versions and SHA-256 hashes:

| Dependency | Version | Note |
|---|---|---|
| llama.cpp | commit in `patches/LLAMA_CPP_COMMIT` | always fetched; `patches/llama.cpp-unlimited-svg.patch` is applied automatically |
| cpp-httplib | 0.69.0 | `find_package(httplib)` first |
| nlohmann/json | 3.12.0 (≥ 3.11 accepted) | `find_package(nlohmann_json)` first |
| lunasvg (with plutovg) | 3.5.0 | `find_package(lunasvg)` first; renders SVG for the quality rating |
| GoogleTest | 1.17.0 | `find_package(GTest)` first, tests only |
| stb_image | from llama.cpp (`vendor/stb`) | |

Because `find_package` is tried first, a vcpkg toolchain (or a system package) can provide
cpp-httplib, nlohmann/json, lunasvg and GoogleTest. llama.cpp needs the patch and is therefore always
fetched; `-DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP=<dir>` uses a local, already patched checkout instead.
Applying the patch needs Git (`git apply`).

## What the llama.cpp patch does

llama.cpp supports DeepSeek-OCR, which Unlimited-SVG is based on. Four things were missing:

1. **Converter**: recognises the architecture `UnlimitedSVGForCausalLM` and its tokenizer
   (DeepSeek-V3 pre-tokenizer plus SVG-specific tokens).
2. **Preprocessing**: a single 2048×2048 view without tiles, as in the reference pipeline,
   controlled by the GGUF keys `clip.vision.preproc_image_size=2048` and `preproc_max_tiles=0`.
3. **Memory**: the global attention of the SAM encoder built a dense bias matrix
   (16384² × 12 heads, 18.9 GB) at 2048 px. It is now computed in chunks of image rows and needs
   ~1.5 GB. On the CPU the result is bit-identical.
4. Nothing changes for DeepSeek-OCR at 1024 px.

## Measurements (RTX 5090, BF16)

| | |
|---|---|
| Image encoding | ~0.5 s |
| Text generation | ~720 tokens/s (simple graphics ≈ 300–600 tokens, complex ones 5,000–20,000) |
| GPU memory of the server | ~10.7 GB with BF16 · ~8.2 GB with Q8_0 |
| Q8_0 vs. BF16 | practically the same quality, Q8_0 ~30 % faster (see "BF16 or Q8_0") |

The image encoder deliberately runs without flash attention: in f16 it deviates 5–9 % from an f32
reference, without flash attention only ~2 %.

---

## 1. Build

Requirements: CMake ≥ 3.28, a C++20 compiler, Git, internet access for the first configure.

```bash
git clone https://github.com/schwitters/vectorpaste.git
cd vectorpaste
```

### Linux

```bash
cmake -B build -DGGML_CUDA=ON          # NVIDIA; or -DGGML_VULKAN=ON, or nothing for CPU only
cmake --build build -j
ctest --test-dir build                 # unit and smoke tests
```

If CMake does not find `nvcc`, pass it explicitly. Some CUDA toolkit installations lack
`nvml.h`; add the directory of a copy of that header to the include path in that case:

```bash
cmake -B build -DGGML_CUDA=ON -DCMAKE_CUDA_COMPILER=/usr/local/cuda/bin/nvcc \
      -DCMAKE_CUDA_ARCHITECTURES=120 \
      -DCMAKE_CUDA_FLAGS="-I<nvml-include-dir>" -DCMAKE_CXX_FLAGS="-I<nvml-include-dir>"
```

`CMAKE_CUDA_ARCHITECTURES=120` targets RTX 50xx; omit it to let CMake choose, or use e.g. `89`
for RTX 40xx.

### Windows

Requirements: Visual Studio 2022 (or the Build Tools) with "Desktop development with C++",
CMake ≥ 3.28 and Git. For the GPU also the CUDA Toolkit (NVIDIA) **or** the Vulkan SDK
(NVIDIA/AMD/Intel).

```bat
cmake -B build -DGGML_CUDA=ON         &:: or -DGGML_VULKAN=ON, or nothing for CPU only
cmake --build build --config Release -j
ctest --test-dir build -C Release
```

With vcpkg, add `-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake`; installed
ports (`cpp-httplib`, `nlohmann-json`, `lunasvg`, `gtest`) are then used instead of downloads.

Result: `build\bin\Release\vectorpaste-server.exe`, statically linked by default
(`VECTORPASTE_STATIC=ON`). With CUDA the executable additionally needs the CUDA runtime DLLs
(`cudart64_*.dll`, `cublas64_*.dll`, `cublasLt64_*.dll`) at run time.
A MinGW cross build for Windows (CPU only) was tested on Linux; the MSVC build was not tested.

### CMake options

| Option | Default | |
|---|---|---|
| `VECTORPASTE_STATIC` | `ON` | Link llama.cpp statically into one executable |
| `VECTORPASTE_BUILD_TESTS` | `ON` | Unit and smoke tests |
| `VECTORPASTE_BUILD_LLAMA_TOOLS` | `OFF` | Also build llama.cpp tools such as `llama-quantize` |

## 2. Get and convert the model (once)

The server reads the model as GGUF files. They are produced once from the original Hugging Face
weights with the converter of the patched llama.cpp, which CMake fetched into
`build/_deps/llama_cpp-src` during step 1. Python ≥ 3.10 is needed for this step only; the GGUF
files can afterwards be copied to any machine, including Windows without Python.

Disk space: ~6.3 GB for the download, ~5.5 GB + 0.8 GB for the BF16 GGUF files, ~3 GB more for Q8_0.

**Linux / macOS**

```bash
L=build/_deps/llama_cpp-src
python3 -m venv .venv-convert
.venv-convert/bin/pip install -r $L/requirements/requirements-convert_hf_to_gguf.txt huggingface_hub

# 1. download the original weights (~6.3 GB) into model/
.venv-convert/bin/hf download baidu/Unlimited-SVG --local-dir model

# 2. convert: language model and vision projector (mmproj)
mkdir -p gguf
.venv-convert/bin/python $L/convert_hf_to_gguf.py model --outtype bf16 --outfile gguf/unlimited-svg-bf16.gguf
.venv-convert/bin/python $L/convert_hf_to_gguf.py model --mmproj --outtype bf16 --outfile gguf/unlimited-svg-mmproj-bf16.gguf

# 3. optional: quantize the language model to Q8_0 (see "BF16 or Q8_0" below)
cmake -B build -DVECTORPASTE_BUILD_LLAMA_TOOLS=ON && cmake --build build --target llama-quantize -j
build/bin/llama-quantize gguf/unlimited-svg-bf16.gguf gguf/unlimited-svg-q8_0.gguf Q8_0
```

**Windows** (Command Prompt, after the MSVC build of step 1)

```bat
set L=build\_deps\llama_cpp-src
py -3 -m venv .venv-convert
.venv-convert\Scripts\pip install -r %L%\requirements\requirements-convert_hf_to_gguf.txt huggingface_hub

.venv-convert\Scripts\hf download baidu/Unlimited-SVG --local-dir model

mkdir gguf
.venv-convert\Scripts\python %L%\convert_hf_to_gguf.py model --outtype bf16 --outfile gguf\unlimited-svg-bf16.gguf
.venv-convert\Scripts\python %L%\convert_hf_to_gguf.py model --mmproj --outtype bf16 --outfile gguf\unlimited-svg-mmproj-bf16.gguf

cmake -B build -DVECTORPASTE_BUILD_LLAMA_TOOLS=ON && cmake --build build --config Release --target llama-quantize
build\bin\Release\llama-quantize gguf\unlimited-svg-bf16.gguf gguf\unlimited-svg-q8_0.gguf Q8_0
```

Result:

| File | Size | |
|---|---|---|
| `gguf/unlimited-svg-bf16.gguf` | 5.5 GB | language model, full precision |
| `gguf/unlimited-svg-q8_0.gguf` | 3.0 GB | language model, 8-bit (optional) |
| `gguf/unlimited-svg-mmproj-bf16.gguf` | 0.8 GB | vision encoder and projector, always BF16 |

Only the mmproj file of the *patched* converter works: an unpatched llama.cpp neither recognises
the architecture nor sets the 2048 px preprocessing keys. The `model/` folder can be deleted after
the conversion.

### BF16 or Q8_0

Measured on 342 real technical-documentation images (RTX 5090, temperature 0, without loop
detection) with `tools/compare_models.py`:

| | BF16 | Q8_0 |
|---|---|---|
| F1, median | 91.4 % | 90.7 % |
| SSIM, median | 0.819 | 0.815 |
| ΔE, median | 8.6 | 9.3 |
| Generation speed | ~675 tokens/s | ~885 tokens/s |
| GPU memory of the server | ~10.7 GB | ~8.2 GB |

Per image, both models are mostly within 1 percentage point F1; larger differences go either way
and are not statistically significant. Q8_0 is the recommended default.

The model is published by Baidu under the MIT license (see `model/LICENSE` after the download).

## 3. Run

```bash
build/bin/vectorpaste-server --model gguf/unlimited-svg-q8_0.gguf --mmproj gguf/unlimited-svg-mmproj-bf16.gguf
# → ready: open http://127.0.0.1:8765/ in your browser
```

Every option can also be set through an environment variable or a JSON config file.
Precedence: defaults < config file < environment < command line.

| Option | Environment variable | Default | |
|---|---|---|---|
| `--config FILE` | `VECTORPASTE_CONFIG` | – | JSON config file (see below) |
| `--model FILE`, `-m` | `VECTORPASTE_MODEL` | – | Language model GGUF (required) |
| `--mmproj FILE` | `VECTORPASTE_MMPROJ` | – | Vision projector GGUF (required) |
| `--host ADDR` | `VECTORPASTE_HOST` | `127.0.0.1` | `0.0.0.0` makes the server reachable from the whole network (there is no authentication!) |
| `--port N` | `VECTORPASTE_PORT` | `8765` | |
| `--gpu-layers N`, `-ngl` | `VECTORPASTE_GPU_LAYERS` | `99` | Layers on the GPU, `0` = CPU only |
| `--context-size N`, `-c` | `VECTORPASTE_CONTEXT_SIZE` | `32768` | Context size in tokens (≥ 2048) |
| `--max-tokens N`, `-n` | `VECTORPASTE_MAX_TOKENS` | `30000` | Maximum generated tokens per image |
| `--threads N`, `-t` | `VECTORPASTE_THREADS` | `0` (automatic) | CPU threads |
| `--loop-min-bytes N` | `VECTORPASTE_LOOP_MIN_BYTES` | `512` | Stop when the output repeats itself over N bytes, `0` = off (see below) |
| `--verbose`, `-v` | `VECTORPASTE_VERBOSE` | off | Verbose logging including llama.cpp output |

Config file example; the keys are the long option names, and relative paths are resolved against
the file's directory:

```json
{
  "model": "../gguf/unlimited-svg-q8_0.gguf",
  "mmproj": "../gguf/unlimited-svg-mmproj-bf16.gguf",
  "host": "0.0.0.0",
  "port": 8765,
  "context-size": 16384
}
```

Invalid values, unknown options and unknown config keys stop the program with an error message
(exit code 2); a failure while loading the model or binding the port exits with code 1.

## Usage

- **Ctrl+V** pastes an image from the clipboard and starts the conversion right away. Drag & drop
  and "Open…" work as well.
- **Temperature**: `0` always gives the same result. 0–0.3 for diagrams, logos and pixel art,
  0.5–0.8 for photos (according to the model authors).
- **Sharp pixel-art scaling**: small images (≤ 256 px) are enlarged to 2048 px without blurring.
  The box is ticked automatically.
- The preview builds up live during generation. **Stop** cancels the generation on the server.
- If the model produces malformed markup for very complex images, the page repairs it through the
  HTML parser. Scripts and `on*` attributes are always removed; the preview shows the SVG as `<img>`.
- **SVG view**: mouse wheel or pinch zooms (around the pointer), dragging pans, a double-click fits
  the image. There are also the buttons −/+, 1:1 and ⤢ (fit). The graphic is re-rasterised at
  every zoom level and stays sharp.
  The "white" box (separately for input and SVG) shows the image on white instead of the
  checkerboard; the browser remembers the choice.
- **Delta** (middle panel): compares the input with the rendered SVG on a common grid, cropped to
  the bounding box of the content (everything that is not white in either image). The input is
  placed centred in the SVG frame, exactly as the model sees it. Display modes:
  - *Heatmap*: faded input as context; red = missing in SVG, blue = extra in SVG, orange = different colour
  - *Overlay*: red channel from the input, green/blue from the SVG – identical areas are grey,
    offsets show up as colour fringes
  - *Difference*: |input − SVG| per channel, amplified 4×
  - *Input only* / *SVG only*: to flip between both in the same crop

  The **accuracy level** next to it (exact, ± 1, ± 2, ± 4 px; default ± 2 px) decides what
  counts as a difference: a pixel is only marked if the other image has no similar colour within
  that distance, and coarser levels also tolerate slightly different shades. Anti-aliasing and
  offsets of a pixel or two, which look identical at normal size, disappear from ± 1–2 px on. The
  level applies to the heatmap, the difference view, the live statistics and the server rating.

  While generating, the delta updates live and shows the mean deviation and the share of differing
  pixels. Once the SVG is final, the page has it rated on the server (`/api/evaluate`) and shows
  the quality metrics instead, led by an overall verdict (see below; the tooltip explains them). The worst tile is outlined
  with a dashed purple frame. The delta can be zoomed and panned like the SVG view.

## API

```bash
curl -X POST -H "Content-Type: image/png" --data-binary @image.png "http://127.0.0.1:8765/api/convert?temperature=0"
```

Send the image with an image content type: cpp-httplib limits bodies declared as
`application/x-www-form-urlencoded` (curl's default for `--data-binary`) to 8 KB and answers
larger ones with HTTP 413.

The response is NDJSON: `{"status":"running"}` (or `"queued"`), then several `{"t":"<svg ..."}` and
finally `{"done":true,"complete":true,"aborted":false,"prompt_tokens":1061,"tokens":527,"tokens_per_second":724.5,...}`
or `{"error":"..."}`. An image that cannot be decoded, an image with an edge longer than
16384 px or an invalid temperature (allowed: 0–2) is answered with HTTP 400 and `{"error":"..."}`.
Requests are processed one after another. If the client closes the connection, generation stops.

**Repetition loops**: occasionally the model gets stuck and repeats the same text (e.g. `0 0 0 …`)
until the token limit. The server watches the end of the output: if one unit of 1–1024 bytes is
repeated at least 4 times over at least `--loop-min-bytes` bytes (default 512), generation stops and
the summary contains `"loop":true` and `"loop_period"` (bytes). Legitimate SVG rarely repeats
identical bytes that long because coordinates change. The SVG is then incomplete; the web UI and
the rating close the open elements.

`GET /api/status` returns `{"model":"<file name>","busy":false,"max_tokens":30000}`.

### Quality rating

`/api/convert?evaluate=true` adds the rating of the generated SVG to the summary line as
`"quality":{...}` (or `"quality_error":"..."`, e.g. for markup the renderer cannot parse).
An existing SVG is rated with:

```bash
curl -F image=@input.png -F svg=@result.svg "http://127.0.0.1:8765/api/evaluate?tolerance=2"
```

`?tolerance=N` (0–8, default 2, also accepted by `/api/convert?evaluate=true`) is the accuracy
level: foreground and edges count as matched if the other image has some within N pixels of the
comparison grid (long edge 1024 px). 0 compares exact positions; 1–2 forgive anti-aliasing and
rounding; 4 also forgives small offsets that are only visible when zoomed in.

The result starts with an overall `verdict` and the `tolerance_px` it was computed with:

| `verdict` | Condition |
|---|---|
| `match` | F1 ≥ 99 % and worst tile ≤ 10 % |
| `minor` | F1 ≥ 95 % and worst tile ≤ 30 % |
| `visible` | F1 ≥ 80 % |
| `poor` | everything else |

The verdict judges shape only, including the worst tile so a single missing symbol is not hidden by
an otherwise perfect image. Colour is reported separately (`mean_delta_e`, `visible_color_ratio`).

Both images are compared on a common grid (long edge 1024 px). The input is placed centred in the
SVG frame as the model sees it; anything the SVG draws outside the input is ignored. The approach
follows the visual checks of libodtrender: foreground (any channel < 245) is matched in both
directions within the chosen tolerance (default 2 px) and normalised by the foreground, so white space cannot dilute
errors, and each 64 px tile is rated separately, so a small missing object cannot hide.

| Field | Meaning |
|---|---|
| `verdict`, `tolerance_px` | overall judgement (see above) and the accuracy level used |
| `missing_ratio` / `recall` | share of the input's foreground without SVG foreground within the tolerance / 1 − that |
| `extra_ratio` / `precision` | share of the SVG's foreground without input foreground within the tolerance / 1 − that |
| `f1` | harmonic mean of recall and precision |
| `edge_error` | edge pixels (contrast > 32 to a neighbour) of both images without a counterpart within the tolerance |
| `worst_tile` | 64 px tile (in input pixels) with the largest share of unmatched foreground, `error` = that share |
| `ssim` | structural similarity of the luminance inside the content bounding box (1 = identical) |
| `mean_delta_e`, `p95_delta_e` | CIEDE2000 colour difference of foreground farther than the tolerance from edges (flat areas) |
| `visible_color_ratio` | share of those pixels with ΔE > 5 (clearly visible) |
| `mean_absolute_error` | mean largest channel difference / 255 inside the content box |
| `svg_bytes`, `svg_elements`, `svg_paths` | size and complexity of the SVG |

These limits are engineering choices, not a validated perceptual model; calibrate thresholds
against images you have judged yourself. The server renders with lunasvg, which may differ from
browsers in details (text needs fonts, filters are partly supported); markup that only the
browser's HTML parser can repair is reported as `quality_error`.

### Comparing models

```bash
build/bin/vectorpaste-server --model gguf/unlimited-svg-q8_0.gguf --mmproj gguf/unlimited-svg-mmproj-bf16.gguf --port 8766 &
python tools/compare_models.py --corpus test/corpus \
    --server BF16=http://127.0.0.1:8765 --server Q8_0=http://127.0.0.1:8766 --out test/compare
```

The tool writes `report.md` (aggregate and per-image metrics), `results.json` and every generated
SVG to the output folder. Images up to 256 px are enlarged to 2048 px with nearest neighbour first,
as the web UI does.

## License

vectorpaste is released under the [MIT License](LICENSE). The patch in `patches/` modifies
llama.cpp, which is also MIT-licensed. The model weights are not part of this repository; they are
published by Baidu under their own license (MIT at the time of writing, see `model/LICENSE` after
the download). The dependencies fetched by CMake keep their respective licenses.
