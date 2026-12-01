# Unlimited-SVG – lokale Weboberfläche (C++)

Kleiner C++-Server mit Weboberfläche: Rastergrafik einfügen (Strg+V, Drag & Drop oder Datei öffnen),
das Modell [baidu/Unlimited-SVG](https://huggingface.co/baidu/Unlimited-SVG) erzeugt daraus ein SVG.
Die Inferenz läuft über [llama.cpp](https://github.com/ggml-org/llama.cpp) (`libllama` + `libmtmd`).
Python wird nur einmalig zum Umwandeln der Modellgewichte gebraucht.

```
Browser (web/index.html)                 unlimited-svg-server (C++)
  Bild einfügen → Canvas                   cpp-httplib (HTTP, Windows/Linux/macOS)
  Alpha auf Weiß, max. 2048 px ─ PNG ──►   stb_image → mtmd: 2048×2048-Gesamtansicht → 1024 Bild-Tokens
  Live-Vorschau, Reparatur   ◄─ NDJSON ─   llama: Prompt "<image> SVG:", Tokens werden gestreamt
  Kopieren / Speichern
```

## Ordner

| Pfad | Inhalt |
|---|---|
| `src/main.cpp` | Server: lädt das Modell und stellt `/`, `/api/status` und `/api/convert` bereit |
| `web/index.html` | Weboberfläche, wird beim Build in die .exe eingebettet |
| `patches/llama.cpp-unlimited-svg.patch` | Nötige Änderungen an llama.cpp (siehe unten) |
| `patches/LLAMA_CPP_COMMIT` | llama.cpp-Commit, auf den der Patch passt |
| `third_party/llama.cpp` | llama.cpp-Quellen mit angewendetem Patch |
| `model/` | Original-Hugging-Face-Repo (safetensors) |
| `space/` | Original-HF-Space (Python/FastAPI, nur als Referenz) |
| `gguf/` | Umgewandelte Gewichte für llama.cpp |

## Was der llama.cpp-Patch macht

llama.cpp unterstützt DeepSeek-OCR, und darauf baut Unlimited-SVG auf. Für Unlimited-SVG fehlten vier Dinge:

1. **Konverter**: erkennt jetzt die Architektur `UnlimitedSVGForCausalLM` und den Tokenizer
   (Pre-Tokenizer wie bei DeepSeek-V3, plus eigene SVG-Tokens).
2. **Vorverarbeitung**: Eine einzige 2048×2048-Gesamtansicht ohne Kacheln, wie in der Referenz-Pipeline.
   Gesteuert wird das über die GGUF-Schlüssel `clip.vision.preproc_image_size=2048` und `preproc_max_tiles=0`.
3. **Speicher**: Die globale Attention im SAM-Encoder baute bei 2048 px eine dichte Bias-Matrix
   (16384² × 12 Heads) und brauchte dafür 18,9 GB. Sie wird jetzt blockweise über Bildzeilen gerechnet
   und braucht nur noch ~1,5 GB. Auf der CPU ist das Ergebnis exakt gleich (Abweichung 0).
4. Für DeepSeek-OCR mit 1024 px ändert sich nichts.

## Gemessen (RTX 5090, BF16)

| | |
|---|---|
| Bild kodieren | ~0,5 s |
| Textgenerierung | ~720 Tokens/s (einfache Grafik ≈ 300–600 Tokens, komplexe 5.000–20.000) |
| GPU-Speicher Server | ~10,7 GB mit BF16 · ~8 GB mit Q8_0 |
| Q8_0 vs. BF16 | Koordinaten weichen um ±1 px ab |

Der Bild-Encoder rechnet absichtlich ohne Flash-Attention: In f16 weicht er 5–9 % von einer f32-Referenz ab,
ohne Flash-Attention nur ~2 %.

---

## 1. Modell umwandeln (einmalig, Linux/macOS/Windows mit Python)

```bash
python -m venv .venv-convert
.venv-convert/bin/pip install -r third_party/llama.cpp/requirements/requirements-convert_hf_to_gguf.txt

python third_party/llama.cpp/convert_hf_to_gguf.py model --outtype bf16 --outfile gguf/unlimited-svg-bf16.gguf
python third_party/llama.cpp/convert_hf_to_gguf.py model --mmproj --outtype bf16 --outfile gguf/unlimited-svg-mmproj-bf16.gguf

# optional, halbiert den VRAM-Bedarf des Sprachmodells (Qualität praktisch gleich):
llama-quantize gguf/unlimited-svg-bf16.gguf gguf/unlimited-svg-q8_0.gguf Q8_0
```

Die fertigen `.gguf`-Dateien kann man einfach auf einen Windows-Rechner kopieren. Python ist dort nicht nötig.

## 2. llama.cpp holen und patchen (frischer Klon)

```bash
git clone https://github.com/ggml-org/llama.cpp third_party/llama.cpp
cd third_party/llama.cpp
git checkout $(cat ../../patches/LLAMA_CPP_COMMIT)
git apply ../../patches/llama.cpp-unlimited-svg.patch
cd ../..
```

## 3a. Bauen unter Linux

```bash
cmake -B build -DGGML_CUDA=ON          # NVIDIA. Alternativ -DGGML_VULKAN=ON oder ohne Option nur CPU
cmake --build build -j --target unlimited-svg-server
```

Hinweis für diesen Server: Im CUDA-13.2-Toolkit unter `/usr/local/cuda` fehlt `nvml.h`.
Deshalb wurde mit dem Header aus `../nvidia-status` gebaut:

```bash
I=/srv/projects/coding/nvidia-status/build/third_party/nvml/include
cmake -B build -DGGML_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=120 -DCMAKE_CUDA_FLAGS="-I$I" -DCMAKE_CXX_FLAGS="-I$I"
```

## 3b. Bauen unter Windows

Voraussetzungen: Visual Studio 2022 (oder die Build Tools) mit „Desktopentwicklung mit C++“, CMake ≥ 3.21 und Git.
Für die GPU zusätzlich das CUDA Toolkit (NVIDIA) **oder** das Vulkan SDK (NVIDIA/AMD/Intel).

```bat
cmake -B build -DGGML_CUDA=ON         &:: oder -DGGML_VULKAN=ON, oder weglassen für CPU
cmake --build build --config Release -j --target unlimited-svg-server
```

Ergebnis: `build\bin\Release\unlimited-svg-server.exe`. Standardmäßig ist alles statisch gelinkt (`USVG_STATIC=ON`).
Bei CUDA braucht die .exe zur Laufzeit außerdem die CUDA-Runtime-DLLs (`cudart64_*.dll`, `cublas64_*.dll`, `cublasLt64_*.dll`).

Ein Cross-Build für Windows mit MinGW (nur CPU) wurde unter Linux erfolgreich getestet.

## 4. Starten

```bash
build/bin/unlimited-svg-server -m gguf/unlimited-svg-q8_0.gguf --mmproj gguf/unlimited-svg-mmproj-bf16.gguf
# → ready: open http://127.0.0.1:8765/ in your browser
```

| Option | Standard | |
|---|---|---|
| `--host` | `127.0.0.1` | `0.0.0.0` macht den Server im ganzen Netz erreichbar (es gibt keine Authentifizierung!) |
| `--port` | `8765` | |
| `-ngl` | `99` | Anzahl Layer auf der GPU, `0` = nur CPU |
| `-c` | `32768` | Kontextgröße |
| `-n` | `30000` | Maximale Anzahl Tokens pro Bild |
| `-t` | auto | CPU-Threads |
| `-v` | aus | Ausführliches Log |

## Bedienung

- **Strg+V** fügt ein Bild aus der Zwischenablage ein und startet die Umwandlung sofort. Drag & Drop und „Öffnen…“ gehen auch.
- **Temperatur**: `0` liefert immer dasselbe Ergebnis. Für Diagramme, Logos und Pixel-Art 0–0,3, für Fotos 0,5–0,8 (laut Modellautoren).
- **Pixel-Art scharf skalieren**: Kleine Bilder (≤ 256 px) werden ohne Weichzeichnen auf 2048 px vergrößert. Der Haken wird automatisch gesetzt.
- Während der Erzeugung baut sich die Vorschau live auf. **Stopp** bricht die Erzeugung auf dem Server ab.
- **SVG-Ansicht**: Mausrad oder Pinch zoomt (um den Mauszeiger), Ziehen verschiebt, Doppelklick passt ein.
  Dazu gibt es die Knöpfe −/+, 1:1 und Einpassen. Die Grafik wird bei jeder Zoomstufe neu gerastert und bleibt scharf.
  Der Haken „weiß“ (bei Eingabe und SVG getrennt) zeigt das Bild auf weißem Hintergrund statt auf dem Schachbrettmuster (wird im Browser gespeichert).
- **Delta** (mittleres Panel): vergleicht Eingabe und gerendertes SVG auf demselben Raster, beschnitten auf die
  Bounding-Box des Inhalts (alles, was in einem der beiden Bilder nicht weiß ist). Die Eingabe wird dabei wie beim Modell
  zentriert in den SVG-Rahmen eingepasst. Darstellungen:
  - *Heatmap*: blasse Eingabe als Kontext; rot = fehlt im SVG, blau = zusätzlich im SVG, orange = andere Farbe
  - *Überlagerung*: Rotkanal aus der Eingabe, Grün/Blau aus dem SVG – deckungsgleich ist grau, Versatz zeigt Farbsäume
  - *Differenz*: |Eingabe − SVG| je Kanal, 4× verstärkt
  - *nur Eingabe* / *nur SVG*: zum Hin- und Herschalten im selben Ausschnitt

  Darunter stehen die mittlere Abweichung und der Anteil abweichender Pixel. Das Delta wird während der Erzeugung live
  aktualisiert und lässt sich wie die SVG-Ansicht zoomen und verschieben.
- Liefert das Modell bei sehr komplexen Bildern fehlerhaftes Markup, repariert die Seite es über den HTML-Parser.
  Skripte und `on*`-Attribute werden in jedem Fall entfernt. Die Vorschau zeigt das SVG als `<img>` an.

## API

```bash
curl -X POST --data-binary @bild.png "http://127.0.0.1:8765/api/convert?temperature=0"
```

Antwort im NDJSON-Format: `{"status":"running"}`, dann mehrere `{"t":"<svg ..."}` und am Ende
`{"done":true,"complete":true,"tokens":527,"tokens_per_second":724.5,...}`.
Anfragen werden nacheinander abgearbeitet. Schließt der Client die Verbindung, bricht die Erzeugung ab.
