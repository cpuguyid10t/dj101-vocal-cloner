# DJ 101 VocalCloner (VST3 / AU / Standalone)

A cross-platform **JUCE (C++20)** DAW audio plugin for **cloud singing voice cloning**, **word-level punch-ins**, and **optional formant-preserving pitch correction**, styled with the **DJ 101** vinyl/chrome/royal-blue aesthetic.

## Features
- **Multi-Provider Singing Voice Conversion:**
  - **Kits AI (Recommended for singing):** Lists both your custom cloned voices (`[Clone]`) and Kits' royalty-free singing models via `GET /api/kits/v1/voice-models`, uploads takes via `POST /voice-conversions`, polls job status automatically, and downloads/resamples output to your DAW's sample rate.
  - **ElevenLabs Voice Changer v2:** Lists your library & cloned voices (`GET /v1/voices`) and converts via `POST /v1/voice-changer/{voice_id}` with Expressive singing mode, semitone pitch shift, and background noise removal.
  - **Custom HTTP Endpoint:** Point at any self-hosted **RVC / Seed-VC** server (RunPod, Modal, or local FastAPI) that accepts multipart WAV uploads.
- **Optional Built-In Pitch Correction (Off-Key Fixer):**
  - **Offline Formant-Preserving TD-PSOLA** with YIN pitch tracking, median glitch filtering, and unvoiced consonant preservation (`s`, `t`, breaths stay crisp).
  - Choose **Key** (`C`–`B`), **Scale** (Major, Natural/Harmonic Minor, Pentatonic, Dorian, Mixolydian, Chromatic), **Strength**, and **Retune Speed**.
  - **Preview Pitch Fix** on any recorded/imported take before spending API credits, and automatically tune off-key notes right before uploading to Kits AI or ElevenLabs.
  - Includes a **Live Pitch Tuner** in the header plus optional **Live Monitor Tune**.
- **Word-Level Punch-In Timeline Engine:**
  - Lock-free DAW transport capture (**DAW Auto-Punch** arms recording and starts/stops with DAW Play/Stop) or drag-and-drop `.wav`/`.mp3`/`.flac` files.
  - Multiple timeline-anchored clips play back at their exact sample positions with smooth raised-cosine edge crossfades (**Punch Fade** slider) while leaving the rest of the vocal track untouched.
- **Secure Local Key Storage:**
  - API keys are saved strictly in your local user config directory (`~/.config/DJ101_VocalCloner/config.json` on Linux, `~/Library/Application Support/DJ101_VocalCloner/config.json` on macOS, `%APPDATA%\DJ101_VocalCloner\config.json` on Windows) and are **never** embedded in DAW project presets.

---

## Setup with Kits AI or ElevenLabs

### Kits AI
1. Sign in to [app.kits.ai](https://app.kits.ai), click **API** in the sidebar, and click **New Token**.
2. *(Optional)* Train a custom singing voice clone in Kits AI—it will appear at the top of the plugin's voice dropdown with a `[Clone]` prefix.
3. In the plugin, select **Kits AI (Singing)**, paste your API key, and click **Refresh Voices**.

### ElevenLabs
1. Sign in to [elevenlabs.io](https://elevenlabs.io), open **API Keys**, and create a key with **Voices** + **Speech-to-Speech / Voice Changer** permissions.
2. In the plugin, select **ElevenLabs**, paste your API key, and click **Refresh Voices**.

### Your Own Modal RVC v2 Server (Recommended for Low Cost & Trained Singer Punch-Ins)
See [`modal_server/README.md`](modal_server/README.md) for the full 4-command setup:
```bash
pip install modal
modal setup
modal secret create dj101-auth DJ101_API_TOKEN="your-secret-token"
modal deploy modal_server/app.py
```
Then select **Modal RVC v2 / Custom HTTP** in the plugin, paste your Modal endpoint URL (`https://<user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run/convert`) and token, and click **Upload / Train** to either install a `.pth`/`.zip` RVC v2 voice instantly or train a new singer from a dry vocal `.wav` on a Modal A10 GPU.

---

## Building Locally

### Prerequisites
- CMake 3.22+ and a C++20 compiler:
  - **macOS:** Xcode Command Line Tools (`xcode-select --install`)
  - **Windows:** Visual Studio 2022 (Desktop Development with C++)
  - **Linux:** GCC/Clang + `libasound2-dev libcurl4-openssl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev`

### Build Commands
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Built plugins are output to `build/VocalCloner_artefacts/Release/`:
- **macOS:** Copy `DJ 101 VocalCloner.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `DJ 101 VocalCloner.component` to `~/Library/Audio/Plug-Ins/Components/`
- **Windows:** Copy `DJ 101 VocalCloner.vst3` to `C:\Program Files\Common Files\VST3\`
- **Linux:** Copy `DJ 101 VocalCloner.vst3` to `~/.vst3/`

### Automated Cloud Builds (No Local Dev Tools Needed)
Push this repository to GitHub and run the **Build DJ 101 VocalCloner** workflow under **Actions** to download ready-to-install macOS (Universal AU + VST3), Windows (VST3), and Linux (VST3) artifacts.
