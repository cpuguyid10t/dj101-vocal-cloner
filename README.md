# DJ 101 VocalCloner (Standalone Studio + VST3 / AU Plugin)

A cross-platform **JUCE (C++20)** audio plugin and **all-in-one Standalone Studio desktop app** powered by **101 Model**, featuring built-in **multi-user beta accounts**, **word-level punch-ins**, **optional formant-preserving pitch correction**, and **one-file installers** for macOS, Windows, and Linux.

## Features
- **Built-In DJ 101 Accounts (Zero Setup for Testers):**
  - Testers sign in or create an account directly inside the app using a beta **Invite Code** — no server URLs, API tokens, or external dashboards exposed.
  - **Per-user voice isolation:** Each user only sees their own trained voices (`[My Voice]`) plus any shared DJ 101 library voices you publish.
  - **Per-user quotas & live upgrades:** Cap voice trainings and conversions per invite code, and grant individual testers more access anytime via `modal_server/admin.py`.
- **All-in-One Standalone Studio Mode (No DAW Required):**
  - Open the **DJ 101 VocalCloner** standalone desktop app (or click **Studio Deck** in the header) to get a built-in **Studio Track Deck** at the top of the UI.
  - **Load Track** (or drag-and-drop any `.wav`/`.mp3`/`.flac`/`.aif` beat or full vocal track), click/drag the waveform timeline to scrub, and press **Spacebar** to play/pause.
  - Click **Train 101 Voice** right from the Studio Deck to upload multiple dry vocal tracks (10–15 min total, with **Add Stems Only** batching) and train a custom **101 Model** voice in one place.
  - Click **REC / PUNCH** to start the loaded track and record a synced vocal punch-in with **zero backing-track bleed** into the vocal take, auto-tune if needed, clone it, hear it locked to the song in **Mix Over Beat** or **Replace Track** mode, and click **Export Mix WAV** to bounce a 24-bit master WAV.
- **Optional Built-In Pitch Correction (Off-Key Fixer):**
  - **Offline Formant-Preserving TD-PSOLA** with YIN pitch tracking, median glitch filtering, and unvoiced consonant preservation (`s`, `t`, breaths stay crisp).
  - Choose **Key** (`C`–`B`), **Scale** (Major, Natural/Harmonic Minor, Pentatonic, Dorian, Mixolydian, Chromatic), **Strength**, and **Retune Speed**.
  - **Preview Pitch Fix** on any recorded/imported take before cloning, plus a **Live Pitch Tuner** in the header and optional **Live Monitor Tune**.
- **Word-Level Punch-In Timeline Engine:**
  - Lock-free DAW transport capture (**DAW Auto-Punch**) or drag-and-drop `.wav`/`.mp3`/`.flac` files.
  - Multiple timeline-anchored clips play back at their exact sample positions with smooth raised-cosine edge crossfades (**Punch Fade** slider) while leaving the rest of the vocal track untouched.
- **Secure Local Session Storage:**
  - Session tokens are saved strictly in the local user config directory (`0600` permissions on POSIX) and are **never** embedded in DAW project presets.

---

## Operator Deployment (101 Model Backend + Baked-In Installers)

### 1. Deploy the `101 Model` Backend to Modal
See [`modal_server/README.md`](modal_server/README.md) for full details:
```bash
pip install modal
modal setup
modal secret create dj101-auth DJ101_API_TOKEN="pick-your-own-admin-secret"
modal deploy modal_server/app.py
```
Copy the printed HTTPS URL (`https://<your-user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run`).

### 2. Bake Your Server URL into the One-File Installers (Hidden from Testers)
1. In GitHub, open **Settings → Secrets and variables → Actions → Variables** and create a repository variable named **`DJ101_SERVER_URL`** with your deployed URL.
2. Run **Actions → Build DJ 101 VocalCloner → Run workflow**.
3. Download the single installer file for your testers under **Artifacts**:
   - **macOS (`DJ101-VocalCloner-macOS-Universal-Installer.pkg`):** Installs **Standalone App** (`/Applications`), **AU**, and **VST3** (Universal Apple Silicon + Intel).
   - **Windows (`DJ101-VocalCloner-Windows-Setup.exe`):** Installs **Standalone App** (Start Menu + Desktop shortcut) and **VST3** (`C:\Program Files\Common Files\VST3\`).
   - **Linux (`DJ101-VocalCloner-Linux-x64-Installer.run`):** Installs **Standalone App** (`~/.local/bin/dj101-vocal-cloner`) and **VST3** (`~/.vst3/`).

### 3. Create Invite Codes & Manage Beta Tester Access
```bash
export DJ101_SERVER_URL="https://<your-user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run"
export DJ101_ADMIN_TOKEN="your-admin-secret"

# Create a beta invite code (10 testers, 2 trainings & 50 clones each)
python modal_server/admin.py create-invite --code DJ101-BETA --uses 10 --trains 2 --conversions 50

# See all testers & live usage
python modal_server/admin.py list-users

# Grant a tester more access anytime (takes effect immediately)
python modal_server/admin.py set-quota mike@studio.com --trains 5 --conversions 250

# Disable a tester & revoke active sessions
python modal_server/admin.py disable-user mike@studio.com
```

---

## Building Locally
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DDJ101_DEFAULT_SERVER_URL="https://your-service-url"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```
