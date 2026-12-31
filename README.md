# DJ 101 VocalCloner (VST3 / AU / Standalone)

A cross-platform **JUCE (C++20)** DAW audio plugin for **cloud singing voice cloning**, **word-level punch-ins**, and **optional formant-preserving pitch correction**, styled with the **DJ 101** vinyl/chrome/royal-blue aesthetic.

## Features
- **Multi-Provider Singing Voice Conversion:**
  - **101 Model (Modal RVC v2 — Recommended for studio punch-ins):** Self-hosted serverless GPU RVC v2 backend (RMVPE + ContentVec + FAISS index) with multi-file dry vocal training (`Upload / Train` or `Train 101 Voice`), staged batch uploads, and instant `.pth`/`.index`/`.zip` model installs.
  - **Kits AI (Singing):** Lists both your custom cloned voices (`[Clone]`) and Kits' royalty-free singing models via `GET /api/kits/v1/voice-models`, uploads takes via `POST /voice-conversions`, polls job status automatically, and downloads/resamples output to your DAW's sample rate.
  - **ElevenLabs Voice Changer v2:** Lists your library & cloned voices (`GET /v1/voices`) and converts via `POST /v1/voice-changer/{voice_id}` with Expressive singing mode, semitone pitch shift, and background noise removal.
- **All-in-One Standalone Studio Mode (No DAW Required):**
  - Open the **DJ 101 VocalCloner** standalone desktop app (or click **Studio Deck** in the header) to get a built-in **Studio Track Deck** at the top of the UI.
  - **Load Track** (or drag-and-drop any `.wav`/`.mp3`/`.flac`/`.aif` beat or full vocal track), click/drag the waveform timeline to scrub, and press **Spacebar** to play/pause.
  - Click **Train 101 Voice** right from the Studio Deck to upload multiple dry vocal tracks (10–15 min total) and train your custom **101 Model** singer in one place.
  - Click **REC / PUNCH** to start the loaded track and record a synced vocal punch-in with **zero backing-track bleed** into the vocal take, auto-tune if needed, clone it, hear it locked to the song in **Mix Over Beat** or **Replace Track** mode, and click **Export Mix WAV** to bounce a 24-bit master WAV.
- **Optional Built-In Pitch Correction (Off-Key Fixer):**
  - **Offline Formant-Preserving TD-PSOLA** with YIN pitch tracking, median glitch filtering, and unvoiced consonant preservation (`s`, `t`, breaths stay crisp).
  - Choose **Key** (`C`–`B`), **Scale** (Major, Natural/Harmonic Minor, Pentatonic, Dorian, Mixolydian, Chromatic), **Strength**, and **Retune Speed**.
  - **Preview Pitch Fix** on any recorded/imported take before spending API credits, and automatically tune off-key notes right before uploading to 101 Model, Kits AI, or ElevenLabs.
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

### 101 Model (Your Own Modal RVC v2 Server — Recommended for Studio Punch-Ins)
See [`modal_server/README.md`](modal_server/README.md) for the full 4-command setup:
```bash
pip install modal
modal setup
modal secret create dj101-auth DJ101_API_TOKEN="your-secret-token"
modal deploy modal_server/app.py
```
Then select **101 Model** in the plugin, paste your endpoint URL (`https://<user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run/convert`) into **101 Model URL** and your token into **API Key**, and click **Upload / Train** to install a `.pth`/`.index`/`.zip` model or train a new singer from multiple dry vocal stems.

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

### One-File Unified Installers (Standalone App + DAW Plugins)
Every push to GitHub automatically builds **one single installer file per OS** under **Actions → Build DJ 101 VocalCloner** that installs **both** the Standalone Studio App and the DAW plugin(s) in one click:
- **macOS (`DJ101-VocalCloner-macOS-Universal-Installer.pkg`):** Double-click to install **DJ 101 VocalCloner.app** (`/Applications`), **AU** (`/Library/Audio/Plug-Ins/Components/`), and **VST3** (`/Library/Audio/Plug-Ins/VST3/`) — Universal Apple Silicon + Intel.
- **Windows (`DJ101-VocalCloner-Windows-Setup.exe`):** Run the setup wizard to install **DJ 101 VocalCloner.exe** (Start Menu + optional Desktop shortcut) and **VST3** (`C:\Program Files\Common Files\VST3\`).
- **Linux (`DJ101-VocalCloner-Linux-x64-Installer.run`):** Run `./DJ101-VocalCloner-Linux-x64-Installer.run` to install the Standalone Studio App (`~/.local/bin/dj101-vocal-cloner` + app menu icon) and **VST3** (`~/.vst3/`).
